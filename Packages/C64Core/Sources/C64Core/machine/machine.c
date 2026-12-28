/* Wires the chips together: the CPU's bus runs through the 6510 port into the PLA's decoding of
 * RAM, ROM and I/O. */
#include "machine/machine.h"

#include <stdlib.h>
#include <string.h>

#include "core/error.h"
#include "machine/machine_internal.h"

/* Levels on the port pins when they are inputs: the pull-ups on LORAM, HIRAM and CHAREN, and
 * the cassette sense line with no key pressed. */
#define PORT_INPUT_LEVELS 0x17u

/* The CPU is mos65xx. A cycle the VIC-II holds makes no bus access (BA, not the CPU, owns the bus
 * then), and the one unstable-opcode constant is the library's default. */
static const m6502_config_t cpu_config = {
    .unstable_magic = M6502_DEFAULT_UNSTABLE_MAGIC,
    .quiet_held_reads = true,
};

_Static_assert(C64_VIC_FRAME_WIDTH == C64_FRAME_MAX_WIDTH, "the public frame width is the chip's");

typedef struct Profile {
    uint32_t clock_hz;
    C64Rect display;
    C64Rect bordered;
} Profile;

static const Profile profiles[] = {
    /* clock, then where the 320x200 window and the usual border fall in the framebuffer */
    [C64_VIDEO_PAL] = { 985248, { 48, 43, 320, 200 }, { 16, 8, 384, 272 } },
    [C64_VIDEO_NTSC] = { 1022727, { 48, 24, 320, 200 }, { 16, 1, 384, 247 } },
};

/* Sixteen colors as 0xRRGGBB: Pepto's measured PAL palette and the later "colodore" one. */
static const uint32_t palettes[C64_PALETTE_COUNT][16] = {
    [C64_PALETTE_PEPTO] = { 0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879,
                            0xB8C76F, 0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284,
                            0x6C5EB5, 0x959595 },
    [C64_PALETTE_COLODORE] = { 0x000000, 0xFFFFFF, 0x813338, 0x75CEC8, 0x8E3C97, 0x56AC4D, 0x2E2C9B,
                               0xEDF171, 0x8E5029, 0x553800, 0xC46C71, 0x4A4A4A, 0x7B7B7B, 0xA9FF9F,
                               0x706DEB, 0xB2B2B2 },
};

/* ---- frames ---- */

static void finish_frame(C64Machine* m) {
    m->vic.frame_done = false;
    m->frames_finished++;
    if (m->frames != NULL) {
        if ((m->capture & C64_CAPTURE_OVERLAY) != 0) {
            machine_apply_overlay(m);
        }
        const Profile* profile = &profiles[m->model.video_standard];
        const C64VideoFrame layout = { .width = C64_VIC_FRAME_WIDTH,
                                       .height = m->vic.height,
                                       .stride = C64_VIC_FRAME_WIDTH * 4,
                                       .display = profile->display,
                                       .bordered = profile->bordered };
        c64_frames_publish(m->frames, &layout);
        m->vic.pixels = c64_frames_back(m->frames);
    }
}

/* ---- public interface ---- */

void c64_machine_set_frame_exchange(C64Machine* machine, C64FrameExchange* frames) {
    if (machine != NULL) {
        machine->frames = frames;
        machine->vic.pixels = frames != NULL ? c64_frames_back(frames) : NULL;
    }
}

void c64_machine_set_audio(C64Machine* machine, C64Audio* audio, uint32_t sample_rate) {
    if (machine != NULL) {
        machine->audio = audio;
        c64_sid_set_sample_rate(&machine->sid, audio != NULL ? sample_rate : 0);
    }
}

void c64_machine_set_voice_mute(C64Machine* machine, unsigned voices) {
    if (machine != NULL) {
        machine->sid.muted = voices & 7u;
    }
}

void c64_machine_set_palette(C64Machine* machine, C64Palette palette) {
    if (machine == NULL || (unsigned)palette >= C64_PALETTE_COUNT) {
        return;
    }
    for (unsigned i = 0; i < 16; i++) {
        const uint32_t rgb = palettes[palette][i];
        const uint8_t bgra[4] = { (uint8_t)rgb, (uint8_t)(rgb >> 8), (uint8_t)(rgb >> 16), 0xFF };
        memcpy(&machine->vic.palette[i], bgra, sizeof bgra);
    }
}

/* A CPU in its power-on state, in front of the port. */
static bool cpu_init(C64Machine* m) {
    const m6502_bus_t bus = c64_port_bus(m->port);

    m->cpu_boundary = false;
    return m6502_init(&m->cpu, &bus, &cpu_config) == M6502_OK;
}

C64Result c64_machine_create(const C64MachineModel* model, C64Machine** out, C64Error* error) {
    C64Machine* m;
    C64Bus system;

    if (out == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine pointer");
    }
    *out = NULL;
    if (model == NULL ||
        (model->video_standard != C64_VIDEO_PAL && model->video_standard != C64_VIDEO_NTSC) ||
        (model->sid_model != C64_SID_6581 && model->sid_model != C64_SID_8580)) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "unknown machine model");
    }
    m = calloc(1, sizeof *m);
    if (m == NULL) {
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate the machine");
    }
    m->break_line = -1;
    m->model = *model;
    m->lines.game = true;
    m->lines.exrom = true;
    c64_vicii_init(&m->vic, model->video_standard == C64_VIDEO_NTSC,
                   &(C64VicMemory){ machine_vic_read, machine_vic_color, machine_vic_cpu_bus, m });
    c64_machine_set_palette(m, C64_PALETTE_PEPTO);
    c64_sid_init(&m->sid, model->sid_model == C64_SID_8580,
                 profiles[model->video_standard].clock_hz);
    /* The time of day counts mains cycles. */
    for (unsigned i = 0; i < 2; i++) {
        c64_cia_init(&m->cia[i], profiles[model->video_standard].clock_hz /
                                     (model->video_standard == C64_VIDEO_PAL ? 50u : 60u));
    }

    m->ram = c64_ram_create(error);
    system = (C64Bus){ machine_bus_read, machine_bus_write, m };
    m->port = m->ram != NULL ? c64_port_create(&system, error) : NULL;
    if (m->port == NULL || !c64_drive_init(&m->drive) || !cpu_init(m)) {
        (void)c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not set up the machine");
        c64_machine_destroy(m);
        return C64_RESULT_OUT_OF_MEMORY;
    }
    *out = m;
    return C64_RESULT_OK;
}

void c64_machine_destroy(C64Machine* machine) {
    if (machine == NULL) {
        return;
    }
    c64_drive_shutdown(&machine->drive);
    c64_port_destroy(machine->port);
    c64_ram_destroy(machine->ram);
    free(machine);
}

C64Result c64_machine_load_firmware(C64Machine* machine, C64FirmwareRole role, const void* bytes,
                                    size_t length, const uint8_t sha256[C64_SHA256_SIZE],
                                    C64Error* error) {
    static const char* const names[] = { "BASIC", "KERNAL", "character", "1541" };
    static const size_t sizes[] = { C64_BASIC_SIZE, C64_KERNAL_SIZE, C64_CHARGEN_SIZE,
                                    C64_DRIVE1541_ROM_SIZE };
    C64Byte* destination;

    if (machine == NULL || bytes == NULL || sha256 == NULL ||
        (role != C64_FIRMWARE_BASIC && role != C64_FIRMWARE_KERNAL &&
         role != C64_FIRMWARE_CHARGEN && role != C64_FIRMWARE_DRIVE1541)) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "invalid firmware arguments");
    }
    if (machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "power off before changing firmware");
    }
    if (length != sizes[role]) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "the %s ROM must be %zu bytes, not %zu", names[role], sizes[role],
                             length);
    }
    if (role == C64_FIRMWARE_DRIVE1541) {
        memcpy(machine->drive.rom, bytes, length);
        memcpy(machine->drive_fingerprint, sha256, C64_SHA256_SIZE);
        machine->drive_rom_loaded = true;
        return C64_RESULT_OK;
    }
    destination = role == C64_FIRMWARE_BASIC    ? machine->basic
                  : role == C64_FIRMWARE_KERNAL ? machine->kernal
                                                : machine->chargen;
    memcpy(destination, bytes, length);
    memcpy(machine->fingerprints[role], sha256, C64_SHA256_SIZE);
    machine->loaded |= 1u << role;
    return C64_RESULT_OK;
}

C64Result c64_machine_set_drive_attached(C64Machine* machine, bool attached, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE,
                             "power off before changing the drive");
    }
    if (attached && !machine->drive_rom_loaded) {
        return c64_error_set(error, C64_RESULT_MISSING_FIRMWARE,
                             "the 1541 ROM is required for a drive");
    }
    machine->drive_attached = attached;
    return C64_RESULT_OK;
}

static C64Result need_drive(const C64Machine* machine, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->drive_attached) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "there is no drive");
    }
    return C64_RESULT_OK;
}

C64Result c64_machine_insert_disk(C64Machine* machine, const void* bytes, size_t length,
                                  bool write_protected, C64Error* error) {
    C64DriveDisk* disk;
    const C64Result result = need_drive(machine, error);

    if (result != C64_RESULT_OK) {
        return result;
    }
    disk = c64_drive_disk_create(bytes, length, write_protected, error);
    if (disk == NULL) {
        return error != NULL && error->code != C64_RESULT_OK ? error->code
                                                             : C64_RESULT_UNSUPPORTED_FORMAT;
    }
    c64_drive_set_disk(&machine->drive, disk);
    return C64_RESULT_OK;
}

void c64_machine_eject_disk(C64Machine* machine) {
    if (need_drive(machine, NULL) == C64_RESULT_OK) {
        c64_drive_set_disk(&machine->drive, NULL);
    }
}

void c64_machine_set_disk_write_protected(C64Machine* machine, bool write_protected) {
    if (need_drive(machine, NULL) == C64_RESULT_OK) {
        c64_drive_set_write_protected(&machine->drive, write_protected);
    }
}

size_t c64_machine_disk_image_size(const C64Machine* machine) {
    if (need_drive(machine, NULL) != C64_RESULT_OK || machine->drive.disk == NULL) {
        return 0;
    }
    return (machine->drive.disk->tracks == 35 ? 683u : 768u) * 256u;
}

C64Result c64_machine_read_disk_image(const C64Machine* machine, void* out, size_t capacity,
                                      size_t* written, C64Error* error) {
    const size_t size = c64_machine_disk_image_size(machine);

    if (out == NULL || written == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "invalid arguments");
    }
    if (size == 0) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "there is no disk");
    }
    if (capacity < size) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                             "the image needs %zu bytes and the buffer has %zu", size, capacity);
    }
    *written = c64_drive_disk_export(machine->drive.disk, out);
    return C64_RESULT_OK;
}

void c64_machine_commit_disk(C64Machine* machine) {
    if (need_drive(machine, NULL) == C64_RESULT_OK && machine->drive.disk != NULL) {
        c64_drive_disk_commit(machine->drive.disk);
    }
}

void c64_machine_get_drive_status(const C64Machine* machine, C64DriveStatus* out) {
    m6502_registers_t cpu;

    if (machine == NULL || out == NULL) {
        return;
    }
    *out = (C64DriveStatus){ 0 };
    if (machine->drive_attached) {
        (void)m6502_get_registers(&machine->drive.cpu, &cpu);
        out->attached = true;
        out->led = c64_drive_led(&machine->drive);
        out->motor = c64_drive_motor(&machine->drive);
        out->track = c64_drive_track(&machine->drive);
        if (machine->drive.disk != NULL) {
            out->disk = true;
            out->write_protected = machine->drive.disk->write_protected;
            out->modified = machine->drive.disk->modified;
        }
        out->pc = cpu.pc;
        (void)m6502_get_cycle_count(&machine->drive.cpu, &out->cycles);
    }
}

/* Real RAM powers on in a pattern that varies from chip to chip, and some software relies on
 * $3FFF being $FF. This is the common one, 64 bytes of $00 then 64 of $FF, the same every time. */
static void fill_ram(C64Ram* ram) {
    for (unsigned address = 0; address < C64_RAM_SIZE; address++) {
        c64_ram_write(ram, (C64Word)address, (address & 0x40u) ? 0xFFu : 0x00u);
    }
}

C64Result c64_machine_power_on(C64Machine* machine, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is already on");
    }
    if (machine->loaded != 0x7u) {
        return c64_error_set(error, C64_RESULT_MISSING_FIRMWARE,
                             "BASIC, KERNAL and character ROMs are all required");
    }
    fill_ram(machine->ram);
    machine->drive_phase = 0;
    c64_drive_power_on(&machine->drive);
    memset(machine->color, 0, sizeof machine->color);
    machine->cycles = 0;
    machine->history_count = 0;
    machine->history_next = 0;
    machine->stepping_over = false;
    machine->watch_pending = false;
    memset(machine->bus_map, 0, sizeof machine->bus_map);
    c64_keyboard_reset(&machine->keyboard);
    memset(machine->pot, 0xFF, sizeof machine->pot);
    memset(machine->mouse_counter, 0, sizeof machine->mouse_counter);
    machine->restore = false;
    (void)cpu_init(machine); /* cannot fail: the same call succeeded in create */
    c64_port_set_inputs(machine->port, PORT_INPUT_LEVELS);
    machine->powered = true;
    c64_machine_reset(machine);
    c64_sid_power_on(&machine->sid);
    return C64_RESULT_OK;
}

void c64_machine_power_off(C64Machine* machine) {
    if (machine != NULL) {
        machine->powered = false;
    }
}

void c64_machine_reset(C64Machine* machine) {
    if (machine == NULL || !machine->powered) {
        return;
    }
    (void)m6502_reset(&machine->cpu);
    machine->cpu_boundary = false;
    c64_port_reset(machine->port);
    machine_update_banking(machine);
    c64_vicii_reset(&machine->vic);
    c64_sid_reset(&machine->sid);
    machine->debug_exit = -1;
    c64_cia_reset(&machine->cia[0]);
    c64_cia_reset(&machine->cia[1]);
    /* The reset line is on the serial bus too, so the drive restarts with the computer. */
    c64_iec_reset(&machine->iec);
    if (machine->drive_attached) {
        c64_drive_reset(&machine->drive);
    }
    machine_sync_iec(machine);
    machine->computer_lines_before = machine->iec.pulled[C64_IEC_COMPUTER];
}

static void report_cycle(C64Machine* m, C64Cycle cycle) {
    m6502_trace_t cpu;

    (void)m6502_get_trace(&m->cpu, &m->cpu_cycle, &cpu);
    m->trace.cycle = cycle;
    m->trace.raster_line = (C64Word)m->vic.line;
    m->trace.raster_cycle = (C64Byte)m->vic.cycle;
    m->trace.cpu_cycle = (C64Byte)cpu.step;
    m->trace.pc = cpu.regs.pc;
    m->trace.ba = m->vic.ba;
    m->trace.irq = m->cia[0].irq || c64_vicii_irq(&m->vic);
    m->trace.nmi = m->cia[1].irq || m->restore;
    if (m->capture != 0) {
        machine_capture(m);
    }
    if (m->hook != NULL) {
        m->hook(m->hook_context, &m->trace);
    }
}

/* The drive's 1 MHz clock against the master clock: a drive cycle is due each time the master
 * cycles add up to one of its periods, so the master clock gives it one or none in a cycle (NTSC)
 * or one or two (PAL). The drive sees the bus as the cycle before left it. */
static void run_drive(C64Machine* m) {
    const uint32_t clock_hz = profiles[m->model.video_standard].clock_hz;

    m->drive_phase += C64_DRIVE1541_CLOCK_HZ;
    while (m->drive_phase >= clock_hz) {
        m->drive_phase -= clock_hz;
        C64IecBus seen = m->iec;
        /* This drive cycle ended less than half of itself after the computer's last change. */
        if (C64_DRIVE1541_CLOCK_HZ - m->drive_phase < clock_hz / 2u) {
            seen.pulled[C64_IEC_COMPUTER] = m->computer_lines_before;
        }
        c64_drive_tick(&m->drive, c64_iec_lines(&seen));
        c64_iec_pull(&m->iec, C64_IEC_DRIVE,
                     c64_drive_pulled_lines(&m->drive, c64_iec_lines(&m->iec)));
    }
    m->computer_lines_before = m->iec.pulled[C64_IEC_COMPUTER];
}

/* One CPU cycle, and whether the next one starts an instruction. The library has no such query, but
 * it says what each cycle was: one that completes anything leaves the CPU at a boundary, a JAM does
 * not, and a fetch RDY holds is repeated, so it leaves the boundary as it was. */
static void tick_cpu(C64Machine* m) {
    m6502_tick_result_t result;

    (void)m6502_tick(&m->cpu, &m->cpu_cycle, &result);
    if (result == M6502_TICK_PROGRESS) {
        m->cpu_boundary = m->cpu_boundary && m->cpu_cycle.held && m->cpu_cycle.sync;
    } else {
        m->cpu_boundary = result != M6502_TICK_JAMMED;
    }
}

void machine_run_cycle(C64Machine* machine, C64Cycle cycle) {
    if (machine->cpu_boundary) {
        m6502_registers_t registers;
        (void)m6502_get_registers(&machine->cpu, &registers);
        machine->instruction_address = registers.pc;
    }
    /* The VIC-II has the first half of the cycle and decides whether the CPU gets the second. */
    c64_vicii_tick(&machine->vic);
    c64_cia_tick(&machine->cia[0]);
    c64_cia_tick(&machine->cia[1]);
    if (machine->drive_attached) {
        run_drive(machine);
    }
    /* The IRQ and NMI lines are wired-OR; BA from the VIC-II is what holds RDY. */
    (void)m6502_set_irq_line(&machine->cpu, machine->cia[0].irq || c64_vicii_irq(&machine->vic));
    (void)m6502_set_nmi_line(&machine->cpu, machine->cia[1].irq || machine->restore);
    (void)m6502_set_rdy_line(&machine->cpu, !machine->vic.ba);
    machine->trace.access = C64_BUS_NONE;
    tick_cpu(machine);
    if (machine->hook != NULL || machine->capture != 0) {
        report_cycle(machine, cycle);
    }
    machine_update_banking(machine); /* the next access sees a changed mapping */
    machine_sync_iec(machine);
    int16_t sample;
    if (c64_sid_tick(&machine->sid, &sample) && machine->audio != NULL) {
        c64_audio_write(machine->audio, sample);
    }
    if (machine->vic.frame_done) {
        finish_frame(machine);
    }
}

C64Result c64_machine_run_cycles(C64Machine* machine, uint64_t count, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    for (uint64_t i = 0; i < count; i++) {
        machine_run_cycle(machine, machine->cycles + i);
    }
    machine->cycles += count;
    return C64_RESULT_OK;
}

void c64_machine_set_key(C64Machine* machine, C64Key key, bool pressed) {
    if (machine == NULL || (unsigned)key >= C64_KEY_COUNT) {
        return;
    }
    if (key == C64_KEY_RESTORE) {
        machine->restore = pressed;
    } else {
        c64_keyboard_set_key(&machine->keyboard, key, pressed);
    }
    machine_update_light_pen(machine);
}

void c64_machine_set_joystick(C64Machine* machine, unsigned port, unsigned switches) {
    if (machine != NULL) {
        c64_keyboard_set_joystick(&machine->keyboard, port, switches);
        machine_update_light_pen(machine);
    }
}

void c64_machine_set_paddles(C64Machine* machine, unsigned port, uint8_t x, uint8_t y) {
    if (machine != NULL && (port == 1 || port == 2)) {
        machine->pot[port - 1][0] = x;
        machine->pot[port - 1][1] = y;
    }
}

/* The 1351 sends its position modulo 64 in bits 6 to 1 of the POT value. An increase in X moves the
 * pointer right, and an increase in Y moves it up (the 1351 manual's driver subtracts it). */
void c64_machine_move_mouse(C64Machine* machine, unsigned port, int dx, int dy) {
    if (machine != NULL && (port == 1 || port == 2)) {
        uint8_t* counter = machine->mouse_counter[port - 1];

        counter[0] = (uint8_t)((counter[0] + dx) & 0x3F);
        counter[1] = (uint8_t)((counter[1] - dy) & 0x3F);
        machine->pot[port - 1][0] = (uint8_t)(counter[0] << 1);
        machine->pot[port - 1][1] = (uint8_t)(counter[1] << 1);
    }
}

void c64_machine_get_snapshot(const C64Machine* machine, C64MachineSnapshot* out) {
    m6502_registers_t cpu;
    bool jammed;

    if (machine == NULL || out == NULL) {
        return;
    }
    (void)m6502_get_registers(&machine->cpu, &cpu);
    (void)m6502_is_jammed(&machine->cpu, &jammed);
    *out = (C64MachineSnapshot){
        .powered = machine->powered,
        .jammed = jammed,
        .clock_hz = profiles[machine->model.video_standard].clock_hz,
        .cycles = machine->cycles,
        .pc = cpu.pc,
        .a = cpu.a,
        .x = cpu.x,
        .y = cpu.y,
        .sp = cpu.sp,
        .p = cpu.p,
        .raster_line = (C64Word)machine->vic.line,
    };
}

void c64_machine_set_cycle_hook(C64Machine* machine, C64CycleHook hook, void* context) {
    if (machine != NULL) {
        machine->hook = hook;
        machine->hook_context = context;
    }
}

int c64_machine_debug_exit(const C64Machine* machine) {
    return machine->debug_exit;
}

C64Byte c64_machine_peek(const C64Machine* machine, C64Word address) {
    if (address < 2) {
        return c64_port_read(machine->port, address, C64_BUS_DEBUG);
    }
    return machine_peek_system(machine, address);
}

void c64_machine_poke(C64Machine* machine, C64Word address, C64Byte value) {
    c64_port_write(machine->port, address, value, C64_BUS_DEBUG);
    machine_update_banking(machine);
    machine_sync_iec(machine);
}
