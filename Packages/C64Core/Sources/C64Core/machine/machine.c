/* Wires the chips together: the CPU's bus runs through the 6510 port into the PLA's decoding of
 * RAM, ROM and I/O. */
#include "machine/machine.h"

#include <stdlib.h>
#include <string.h>

#include "audio/ring.h"
#include "audio/sid.h"
#include "core/bus.h"
#include "core/error.h"
#include "cpu/cpu6502.h"
#include "cpu/port6510.h"
#include "hardware/pla.h"
#include "io/cia.h"
#include "media/prg.h"
#include "memory/memory.h"
#include "video/frames.h"
#include "video/vicii.h"

/* Levels on the port pins when they are inputs: the pull-ups on LORAM, HIRAM and CHAREN, and
 * the cassette sense line with no key pressed. */
#define PORT_INPUT_LEVELS 0x17u
#define COLOR_RAM_SIZE 1024u
/* Where the KERNAL keeps typed characters and their number. */
#define KEY_BUFFER 0x0277u
#define KEY_COUNT 0x00C6u
/* KERNAL and BASIC variables that loading a program involves. */
#define MESSAGE_FLAG 0x009Du /* $80 while BASIC is in direct mode */
#define MESSAGE_DIRECT_MODE 0x80u
#define BASIC_VARIABLES 0x002Du
#define BASIC_ARRAYS 0x002Fu
#define BASIC_ARRAYS_END 0x0031u
#define LOAD_END 0x00AEu
#define KEY_BUFFER_SIZE 10u
/* A mirror of an unused SID register, where the VICE test programs report their result. */
#define DEBUG_EXIT_ADDRESS 0xD7FFu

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

struct C64Machine {
    C64MachineModel model;
    C64Cpu* cpu;
    C64Port* port;
    C64Ram* ram;
    C64VicII vic;
    C64FrameExchange* frames; /* borrowed; may be NULL */
    C64Sid sid;
    C64Audio* audio;   /* borrowed; may be NULL */
    int debug_exit;    /* the last value written to $D7FF, or -1; test programs report there */
    C64CycleHook hook; /* may be NULL */
    void* hook_context;
    C64CycleTrace trace; /* the CPU's access in the current cycle; used only with a hook */
    C64PlaLines lines;
    bool powered;
    C64Cycle cycles;
    C64Byte color[COLOR_RAM_SIZE];
    C64Cia cia[2]; /* CIA 1 at $DC00, CIA 2 at $DD00 */
    uint64_t keys; /* matrix keys held down, bit per C64Key */
    bool restore;
    unsigned joysticks[2]; /* C64_JOY_* bits for ports 1 and 2 */
    C64Byte basic[C64_BASIC_SIZE];
    C64Byte kernal[C64_KERNAL_SIZE];
    C64Byte chargen[C64_CHARGEN_SIZE];
    uint8_t fingerprints[3][C64_SHA256_SIZE];
    unsigned loaded; /* bit per C64FirmwareRole */
};

/* ---- what is on the port lines ---- */

/* CIA 1's ports scan the keyboard matrix, with the joysticks on the same lines. A pressed key
 * joins one line of each port, so a low level spreads through every pressed key that touches it,
 * which reproduces ghosting. */
static void cia1_pins(const C64Machine* m, C64Byte* a, C64Byte* b) {
    unsigned lines_a = c64_cia_output_a(&m->cia[0]) & ~m->joysticks[1];
    unsigned lines_b = c64_cia_output_b(&m->cia[0]) & ~m->joysticks[0];
    bool changed = m->keys != 0;

    while (changed) {
        changed = false;
        for (unsigned key = 0; key < 64; key++) {
            if ((m->keys & (1ull << key)) == 0) {
                continue;
            }
            const unsigned bit_a = 1u << (key / 8);
            const unsigned bit_b = 1u << (key % 8);
            if (((lines_a & bit_a) == 0) != ((lines_b & bit_b) == 0)) {
                lines_a &= ~bit_a;
                lines_b &= ~bit_b;
                changed = true;
            }
        }
    }
    *a = (C64Byte)lines_a;
    *b = (C64Byte)lines_b;
}

/* CIA 2 port A: bits 0-1 the VIC bank, 3-5 drive the serial bus through inverters, 6-7 read the
 * clock and data lines. Nothing else is on the bus until Phase 9. */
static void cia2_pins(const C64Machine* m, C64Byte* a, C64Byte* b) {
    unsigned lines = c64_cia_output_a(&m->cia[1]);

    if (lines & 0x10u) {
        lines &= ~0x40u;
    }
    if (lines & 0x20u) {
        lines &= ~0x80u;
    }
    *a = (C64Byte)lines;
    *b = c64_cia_output_b(&m->cia[1]);
}

static void port_pins(const C64Machine* m, unsigned chip, C64Byte* a, C64Byte* b) {
    if (chip == 0) {
        cia1_pins(m, a, b);
    } else {
        cia2_pins(m, a, b);
    }
}

/* ---- I/O area, $D000-$DFFF ---- */

/* Everything here but the VIC-II's collision registers reads without side effects. */
static C64Byte io_peek(const C64Machine* m, C64Word address) {
    const unsigned page = (address >> 8) & 0x0Fu;
    const C64Byte open = m->vic.data_bus;

    if (page < 0x4) {
        return c64_vicii_peek(&m->vic, address);
    }
    if (page < 0x8) {
        return c64_sid_read(&m->sid, address);
    }
    if (page < 0xC) {
        return (C64Byte)((open & 0xF0u) | m->color[address & (COLOR_RAM_SIZE - 1u)]);
    }
    if (page < 0xE) {
        C64Byte a;
        C64Byte b;
        port_pins(m, page - 0xC, &a, &b);
        return c64_cia_peek(&m->cia[page - 0xC], address, a, b);
    }
    return open; /* cartridge I/O: nothing there */
}

static void io_write(C64Machine* m, C64Word address, C64Byte value) {
    const unsigned page = (address >> 8) & 0x0Fu;

    if (page < 0x4) {
        c64_vicii_write(&m->vic, address, value);
    } else if (page < 0x8) {
        if (address == DEBUG_EXIT_ADDRESS) {
            m->debug_exit = value;
        }
        c64_sid_write(&m->sid, address, value);
    } else if (page < 0xC) {
        m->color[address & (COLOR_RAM_SIZE - 1u)] = value & 0x0Fu;
    } else if (page == 0xC || page == 0xD) {
        c64_cia_write(&m->cia[page - 0xC], address, value);
    }
}

/* ---- system bus, downstream of the processor port ---- */

static C64Byte peek_system(const C64Machine* m, C64Word address) {
    switch (c64_pla_cpu_read(&m->lines, address)) {
        case C64_MAP_RAM:
            return c64_ram_read(m->ram, address);
        case C64_MAP_BASIC:
            return m->basic[address & (C64_BASIC_SIZE - 1u)];
        case C64_MAP_KERNAL:
            return m->kernal[address & (C64_KERNAL_SIZE - 1u)];
        case C64_MAP_CHARGEN:
            return m->chargen[address & (C64_CHARGEN_SIZE - 1u)];
        case C64_MAP_IO:
            return io_peek(m, address);
        case C64_MAP_ROML: /* no cartridges until Phase 7 */
        case C64_MAP_ROMH:
        case C64_MAP_OPEN:
            break;
    }
    /* Nothing drives the bus: the VIC-II's last first-half fetch is still on it. */
    return m->vic.data_bus;
}

static void note_access(C64Machine* m, C64BusAccess access, C64Word address, C64Byte value) {
    m->trace.access = access;
    m->trace.address = address;
    m->trace.value = value;
}

static C64Byte bus_read(void* context, C64Word address, C64BusSource source) {
    C64Machine* m = context;
    const C64Byte value = peek_system(m, address);

    if (source == C64_BUS_CPU) {
        note_access(m, C64_BUS_READ, address, value);
    }

    /* A real read of some chip registers clears or latches something. */
    if (source != C64_BUS_DEBUG && address >= 0xD000 && address < 0xE000 &&
        c64_pla_cpu_read(&m->lines, address) == C64_MAP_IO) {
        if (address < 0xD400) {
            (void)c64_vicii_read(&m->vic, address);
        } else if (address >= 0xDC00 && address < 0xDE00) {
            (void)c64_cia_read(&m->cia[(address >> 8) - 0xDC], address, 0, 0);
        }
    }
    return value;
}

static void bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    C64Machine* m = context;

    if (source == C64_BUS_CPU) {
        note_access(m, C64_BUS_WRITE, address, value);
    }
    switch (c64_pla_cpu_write(&m->lines, address)) {
        case C64_MAP_RAM:
            c64_ram_write(m->ram, address, value);
            break;
        case C64_MAP_IO:
            io_write(m, address, value);
            break;
        default:
            break;
    }
}

/* ---- what the VIC-II sees ---- */

/* CIA 2 port A bits 0 and 1 choose one of four 16 KiB banks, inverted. */
static C64Word vic_bank(const C64Machine* m) {
    const unsigned inverted = ~(unsigned)c64_cia_output_a(&m->cia[1]);
    return (C64Word)((inverted & 3u) << 14);
}

/* The signatures are fixed by C64VicMemory, so context cannot be const. */
// cppcheck-suppress constParameterCallback
static C64Byte vic_read(void* context, C64Word address) {
    const C64Machine* m = context;
    const C64Word full = (C64Word)(vic_bank(m) | address);

    switch (c64_pla_vic_read(&m->lines, full)) {
        case C64_MAP_CHARGEN:
            return m->chargen[address & (C64_CHARGEN_SIZE - 1u)];
        case C64_MAP_RAM:
            return c64_ram_read(m->ram, full);
        default: /* cartridge ROM: none until Phase 7 */
            return 0xFF;
    }
}

/* Asked for only while the CPU is in the first cycles of a bad line forced on it: the byte at its
 * program counter stands for the opcode it is about to read. */
/* The signature is fixed by C64VicMemory, so context cannot be const. */
// cppcheck-suppress constParameterCallback
static C64Byte vic_cpu_bus(void* context) {
    const C64Machine* m = context;
    C64CpuState state;

    c64_cpu_get_state(m->cpu, &state);
    return c64_machine_peek(m, state.pc);
}

// cppcheck-suppress constParameterCallback
static C64Byte vic_color(void* context, C64Word index) {
    const C64Machine* m = context;
    return m->color[index & (COLOR_RAM_SIZE - 1u)];
}

/* The PLA sees the port's pins, not the port. */
static void update_banking(C64Machine* m) {
    const C64Byte pins = c64_port_pins(m->port);
    m->lines.loram = (pins & 0x01u) != 0;
    m->lines.hiram = (pins & 0x02u) != 0;
    m->lines.charen = (pins & 0x04u) != 0;
}

/* ---- frames ---- */

static void finish_frame(C64Machine* m) {
    m->vic.frame_done = false;
    if (m->frames != NULL) {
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

C64Result c64_machine_create(const C64MachineModel* model, C64Machine** out, C64Error* error) {
    C64Machine* m;
    C64Bus system;
    C64Bus cpu_bus;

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
    m->model = *model;
    m->lines.game = true;
    m->lines.exrom = true;
    c64_vicii_init(&m->vic, model->video_standard == C64_VIDEO_NTSC,
                   &(C64VicMemory){ vic_read, vic_color, vic_cpu_bus, m });
    c64_machine_set_palette(m, C64_PALETTE_PEPTO);
    c64_sid_init(&m->sid, model->sid_model == C64_SID_8580,
                 profiles[model->video_standard].clock_hz);
    /* The time of day counts mains cycles. */
    for (unsigned i = 0; i < 2; i++) {
        c64_cia_init(&m->cia[i], profiles[model->video_standard].clock_hz /
                                     (model->video_standard == C64_VIDEO_PAL ? 50u : 60u));
    }

    m->ram = c64_ram_create(error);
    system = (C64Bus){ bus_read, bus_write, m };
    m->port = m->ram != NULL ? c64_port_create(&system, error) : NULL;
    if (m->port != NULL) {
        cpu_bus = c64_port_bus(m->port);
        m->cpu = c64_cpu_create(&cpu_bus, error);
    }
    if (m->cpu == NULL) {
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
    c64_cpu_destroy(machine->cpu);
    c64_port_destroy(machine->port);
    c64_ram_destroy(machine->ram);
    free(machine);
}

C64Result c64_machine_load_firmware(C64Machine* machine, C64FirmwareRole role, const void* bytes,
                                    size_t length, const uint8_t sha256[C64_SHA256_SIZE],
                                    C64Error* error) {
    static const char* const names[] = { "BASIC", "KERNAL", "character" };
    static const size_t sizes[] = { C64_BASIC_SIZE, C64_KERNAL_SIZE, C64_CHARGEN_SIZE };
    C64Byte* destination;

    if (machine == NULL || bytes == NULL || sha256 == NULL ||
        (role != C64_FIRMWARE_BASIC && role != C64_FIRMWARE_KERNAL &&
         role != C64_FIRMWARE_CHARGEN)) {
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
    destination = role == C64_FIRMWARE_BASIC    ? machine->basic
                  : role == C64_FIRMWARE_KERNAL ? machine->kernal
                                                : machine->chargen;
    memcpy(destination, bytes, length);
    memcpy(machine->fingerprints[role], sha256, C64_SHA256_SIZE);
    machine->loaded |= 1u << role;
    return C64_RESULT_OK;
}

/* Real RAM powers on in a pattern that varies from chip to chip, and some software relies on
 * $3FFF being $FF. This is the common one, 64 bytes of $00 then 64 of $FF, the same every time. */
static void fill_ram(C64Ram* ram) {
    for (unsigned address = 0; address < C64_RAM_SIZE; address++) {
        c64_ram_write(ram, (C64Word)address, (address & 0x40u) ? 0xFFu : 0x00u);
    }
}

C64Result c64_machine_power_on(C64Machine* machine, C64Error* error) {
    static const C64CpuState cold = { 0 };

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
    memset(machine->color, 0, sizeof machine->color);
    machine->cycles = 0;
    machine->keys = 0;
    machine->restore = false;
    machine->joysticks[0] = machine->joysticks[1] = 0;
    c64_cpu_set_nmi(machine->cpu, C64_LINE_RESTORE, false);
    c64_cpu_set_state(machine->cpu, &cold);
    c64_port_set_inputs(machine->port, PORT_INPUT_LEVELS);
    machine->powered = true;
    c64_machine_reset(machine);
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
    c64_cpu_reset(machine->cpu);
    c64_port_reset(machine->port);
    update_banking(machine);
    c64_vicii_reset(&machine->vic);
    c64_sid_reset(&machine->sid);
    machine->debug_exit = -1;
    c64_cia_reset(&machine->cia[0]);
    c64_cia_reset(&machine->cia[1]);
    c64_cpu_set_irq(machine->cpu, C64_LINE_VIC, false);
    c64_cpu_set_irq(machine->cpu, C64_LINE_CIA1, false);
    c64_cpu_set_nmi(machine->cpu, C64_LINE_CIA2, false);
    c64_cpu_set_rdy_hold(machine->cpu, C64_LINE_VIC, false);
}

static void report_cycle(C64Machine* m, C64Cycle cycle) {
    C64CpuState state;

    c64_cpu_get_state(m->cpu, &state);
    m->trace.cycle = cycle;
    m->trace.raster_line = (C64Word)m->vic.line;
    m->trace.raster_cycle = (C64Byte)m->vic.cycle;
    m->trace.cpu_cycle = (C64Byte)c64_cpu_instruction_cycle(m->cpu);
    m->trace.pc = state.pc;
    m->trace.ba = m->vic.ba;
    m->trace.irq = m->cia[0].irq || c64_vicii_irq(&m->vic);
    m->trace.nmi = m->cia[1].irq || m->restore;
    m->hook(m->hook_context, &m->trace);
}

C64Result c64_machine_run_cycles(C64Machine* machine, uint64_t count, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    for (uint64_t i = 0; i < count; i++) {
        /* The VIC-II has the first half of the cycle and decides whether the CPU gets the
         * second. */
        c64_vicii_tick(&machine->vic);
        c64_cia_tick(&machine->cia[0]);
        c64_cia_tick(&machine->cia[1]);
        c64_cpu_set_irq(machine->cpu, C64_LINE_CIA1, machine->cia[0].irq);
        c64_cpu_set_nmi(machine->cpu, C64_LINE_CIA2, machine->cia[1].irq);
        c64_cpu_set_irq(machine->cpu, C64_LINE_VIC, c64_vicii_irq(&machine->vic));
        c64_cpu_set_rdy_hold(machine->cpu, C64_LINE_VIC, machine->vic.ba);
        machine->trace.access = C64_BUS_NONE;
        c64_cpu_tick(machine->cpu);
        if (machine->hook != NULL) {
            report_cycle(machine, machine->cycles + i);
        }
        update_banking(machine); /* the next access sees a changed mapping */
        int16_t sample;
        if (c64_sid_tick(&machine->sid, &sample) && machine->audio != NULL) {
            c64_audio_write(machine->audio, sample);
        }
        if (machine->vic.frame_done) {
            finish_frame(machine);
        }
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
        c64_cpu_set_nmi(machine->cpu, C64_LINE_RESTORE, pressed);
    } else if (pressed) {
        machine->keys |= 1ull << (unsigned)key;
    } else {
        machine->keys &= ~(1ull << (unsigned)key);
    }
}

void c64_machine_set_joystick(C64Machine* machine, unsigned port, unsigned switches) {
    if (machine != NULL && (port == 1 || port == 2)) {
        machine->joysticks[port - 1] = switches & 0x1Fu;
    }
}

static void write_pointer(C64Machine* machine, C64Word address, C64Word value) {
    c64_ram_write(machine->ram, address, (C64Byte)value);
    c64_ram_write(machine->ram, (C64Word)(address + 1), (C64Byte)(value >> 8));
}

size_t c64_machine_type_text(C64Machine* machine, const uint8_t* petscii, size_t length) {
    size_t count;

    if (machine == NULL || petscii == NULL || !machine->powered ||
        c64_ram_read(machine->ram, KEY_COUNT) != 0) {
        return 0;
    }
    count = length < KEY_BUFFER_SIZE ? length : KEY_BUFFER_SIZE;
    for (size_t i = 0; i < count; i++) {
        c64_ram_write(machine->ram, (C64Word)(KEY_BUFFER + i), petscii[i]);
    }
    c64_ram_write(machine->ram, KEY_COUNT, (C64Byte)count);
    return count;
}

bool c64_machine_basic_ready(const C64Machine* machine) {
    return machine != NULL && machine->powered &&
           c64_ram_read(machine->ram, MESSAGE_FLAG) == MESSAGE_DIRECT_MODE;
}

C64Result c64_machine_load_prg(C64Machine* machine, const void* bytes, size_t length,
                               C64Program* out, C64Error* error) {
    C64Program program;
    const C64Byte* data;
    C64Result result;
    C64Word end;

    if (machine == NULL || !machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    result = c64_prg_read(bytes, length, &program, &data, error);
    if (result != C64_RESULT_OK) {
        return result;
    }
    result = c64_ram_load(machine->ram, program.address, data, program.length, error);
    if (result != C64_RESULT_OK) {
        return result;
    }
    /* What LOAD leaves behind. A program ending at $FFFF wraps to 0, as it would there. */
    end = (C64Word)(program.address + program.length);
    write_pointer(machine, LOAD_END, end);
    if (program.basic) {
        write_pointer(machine, BASIC_VARIABLES, end);
        write_pointer(machine, BASIC_ARRAYS, end);
        write_pointer(machine, BASIC_ARRAYS_END, end);
    }
    if (out != NULL) {
        *out = program;
    }
    return C64_RESULT_OK;
}

void c64_machine_get_snapshot(const C64Machine* machine, C64MachineSnapshot* out) {
    C64CpuState cpu;

    if (machine == NULL || out == NULL) {
        return;
    }
    c64_cpu_get_state(machine->cpu, &cpu);
    *out = (C64MachineSnapshot){
        .powered = machine->powered,
        .jammed = c64_cpu_is_jammed(machine->cpu),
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
        C64Bus bus = c64_port_bus(machine->port);
        return bus.read(bus.context, address, C64_BUS_DEBUG);
    }
    return peek_system(machine, address);
}

void c64_machine_poke(C64Machine* machine, C64Word address, C64Byte value) {
    C64Bus bus = c64_port_bus(machine->port);
    bus.write(bus.context, address, value, C64_BUS_DEBUG);
    update_banking(machine);
}
