/* Wires the chips together: the CPU's bus runs through the 6510 port into the PLA's decoding of
 * RAM, ROM and I/O. */
#include "machine/machine.h"

#include <stdlib.h>
#include <string.h>

#include "core/bus.h"
#include "core/error.h"
#include "cpu/cpu6502.h"
#include "cpu/port6510.h"
#include "hardware/pla.h"
#include "memory/memory.h"
#include "video/raster.h"

/* Levels on the port pins when they are inputs: the pull-ups on LORAM, HIRAM and CHAREN, and
 * the cassette sense line with no key pressed. */
#define PORT_INPUT_LEVELS 0x17u
#define COLOR_RAM_SIZE 1024u

typedef struct Profile {
    uint32_t clock_hz;
    unsigned cycles_per_line;
    unsigned lines_per_frame;
} Profile;

static const Profile profiles[] = {
    [C64_VIDEO_PAL] = { 985248, 63, 312 },
    [C64_VIDEO_NTSC] = { 1022727, 65, 263 },
};

struct C64Machine {
    C64MachineModel model;
    C64Cpu* cpu;
    C64Port* port;
    C64Ram* ram;
    C64Raster raster;
    C64PlaLines lines;
    bool powered;
    C64Cycle cycles;
    /* The last byte on the data bus, read back where nothing drives it. */
    C64Byte data_bus;
    C64Byte color[COLOR_RAM_SIZE];
    /* CIA registers as plain storage until Phase 4: no timers, keyboard or interrupts. */
    C64Byte cia[2][16];
    C64Byte basic[C64_BASIC_SIZE];
    C64Byte kernal[C64_KERNAL_SIZE];
    C64Byte chargen[C64_CHARGEN_SIZE];
    uint8_t fingerprints[3][C64_SHA256_SIZE];
    unsigned loaded; /* bit per C64FirmwareRole */
};

/* ---- I/O area, $D000-$DFFF ---- */

/* Port pins read the latch where they are outputs and high where nothing pulls them down. */
static C64Byte cia_read(const C64Byte registers[16], unsigned reg) {
    switch (reg) {
        case 0x0: /* port A, with its direction register at 2 */
            return (C64Byte)(registers[0] | ~registers[2]);
        case 0x1: /* port B, with its direction register at 3 */
            return (C64Byte)(registers[1] | ~registers[3]);
        case 0xD: /* interrupt flags: nothing raises any yet */
            return 0;
        default:
            return registers[reg];
    }
}

static C64Byte io_read(const C64Machine* m, C64Word address) {
    const unsigned page = (address >> 8) & 0x0Fu;

    if (page < 0x4) {
        return c64_raster_read(&m->raster, address);
    }
    if (page < 0x8) {
        return m->data_bus; /* SID: not until Phase 5 */
    }
    if (page < 0xC) {
        return (C64Byte)((m->data_bus & 0xF0u) | m->color[address & (COLOR_RAM_SIZE - 1u)]);
    }
    if (page < 0xE) {
        return cia_read(m->cia[page - 0xC], address & 0x0Fu);
    }
    return m->data_bus; /* cartridge I/O: nothing there */
}

static void io_write(C64Machine* m, C64Word address, C64Byte value) {
    const unsigned page = (address >> 8) & 0x0Fu;

    if (page < 0x4) {
        c64_raster_write(&m->raster, address, value);
    } else if (page >= 0x8 && page < 0xC) {
        m->color[address & (COLOR_RAM_SIZE - 1u)] = value & 0x0Fu;
    } else if (page == 0xC || page == 0xD) {
        m->cia[page - 0xC][address & 0x0Fu] = value;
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
            return io_read(m, address);
        case C64_MAP_ROML: /* no cartridges until Phase 7 */
        case C64_MAP_ROMH:
        case C64_MAP_OPEN:
            break;
    }
    return m->data_bus;
}

static C64Byte bus_read(void* context, C64Word address, C64BusSource source) {
    C64Machine* m = context;
    const C64Byte value = peek_system(m, address);

    if (source != C64_BUS_DEBUG) {
        m->data_bus = value;
    }
    return value;
}

static void bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    C64Machine* m = context;

    if (source != C64_BUS_DEBUG) {
        m->data_bus = value;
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

/* The PLA sees the port's pins, not the port. */
static void update_banking(C64Machine* m) {
    const C64Byte pins = c64_port_pins(m->port);
    m->lines.loram = (pins & 0x01u) != 0;
    m->lines.hiram = (pins & 0x02u) != 0;
    m->lines.charen = (pins & 0x04u) != 0;
}

/* ---- public interface ---- */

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
    c64_raster_init(&m->raster, profiles[model->video_standard].cycles_per_line,
                    profiles[model->video_standard].lines_per_frame);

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

C64Result c64_machine_power_on(C64Machine* machine, C64Error* error) {
    static const C64CpuState cold = { 0 };
    static const C64Byte zeros[256];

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
    /* Real RAM powers on in a chip-dependent pattern; zeros keep runs repeatable. */
    for (unsigned page = 0; page < 256; page++) {
        (void)c64_ram_load(machine->ram, (C64Word)(page << 8), zeros, sizeof zeros, NULL);
    }
    memset(machine->color, 0, sizeof machine->color);
    machine->data_bus = 0;
    machine->cycles = 0;
    c64_cpu_set_state(machine->cpu, &cold);
    c64_cpu_set_irq(machine->cpu, false);
    c64_cpu_set_nmi(machine->cpu, false);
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
    c64_raster_reset(&machine->raster);
    memset(machine->cia, 0, sizeof machine->cia);
}

C64Result c64_machine_run_cycles(C64Machine* machine, uint64_t count, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    for (uint64_t i = 0; i < count; i++) {
        c64_cpu_tick(machine->cpu);
        update_banking(machine); /* the next access sees a changed mapping */
        c64_raster_tick(&machine->raster);
    }
    machine->cycles += count;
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
        .raster_line = (C64Word)machine->raster.line,
    };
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
