/* The C64's address space: the CPU's bus below the processor port, the I/O area, and the VIC-II's
 * separate view of memory. */
#include "machine/machine_internal.h"

#include "machine/machine.h"

/* A mirror of an unused SID register, where the VICE test programs report their result. */
#define DEBUG_EXIT_ADDRESS 0xD7FFu

/* CIA 2 port A: bits 0-1 the VIC bank, bits 3-5 pull ATN, CLK and DATA low through inverters,
 * and bits 6-7 read the clock and data lines as they are on the bus. */
enum { CIA2_ATN_OUT = 0x08, CIA2_CLK_OUT = 0x10, CIA2_DATA_OUT = 0x20 };
enum { CIA2_CLK_IN = 0x40, CIA2_DATA_IN = 0x80 };

void machine_sync_iec(C64Machine* m) {
    const C64Byte out = c64_cia_output_a(&m->cia[1]);

    c64_iec_pull(&m->iec, C64_IEC_COMPUTER,
                 (uint8_t)(((out & CIA2_ATN_OUT) ? C64_IEC_ATN : 0) |
                           ((out & CIA2_CLK_OUT) ? C64_IEC_CLK : 0) |
                           ((out & CIA2_DATA_OUT) ? C64_IEC_DATA : 0)));
}

static void cia2_pins(const C64Machine* m, C64Byte* a, C64Byte* b) {
    const uint8_t bus = c64_iec_lines(&m->iec);
    unsigned lines = c64_cia_output_a(&m->cia[1]);

    if (bus & C64_IEC_CLK) {
        lines &= ~(unsigned)CIA2_CLK_IN;
    }
    if (bus & C64_IEC_DATA) {
        lines &= ~(unsigned)CIA2_DATA_IN;
    }
    *a = (C64Byte)lines;
    *b = c64_cia_output_b(&m->cia[1]);
}

void machine_port_pins(const C64Machine* m, unsigned chip, C64Byte* a, C64Byte* b) {
    if (chip == 0) {
        c64_keyboard_pins(&m->keyboard, c64_cia_output_a(&m->cia[0]), c64_cia_output_b(&m->cia[0]),
                          a, b);
    } else {
        cia2_pins(m, a, b);
    }
}

void machine_update_light_pen(C64Machine* m) {
    C64Byte a;
    C64Byte b;

    machine_port_pins(m, 0, &a, &b);
    c64_vicii_set_light_pen(&m->vic, (b & 0x10u) != 0);
}

/* ---- I/O area, $D000-$DFFF ---- */

/* The SID sees one control port's POT lines at a time, chosen by CIA 1's port A bits 7 and 6: 01
 * connects port 1 and 10 connects port 2. With both or neither, nothing is connected and the
 * reading is 255 (what happens on real hardware then is not modeled). reg is 0 for X and 1 for
 * Y. */
static C64Byte pot_value(const C64Machine* m, unsigned reg) {
    const unsigned select = ((m->cia[0].port_a | (C64Byte)~m->cia[0].ddr_a) >> 6) & 3u;

    return (select == 1u || select == 2u) ? m->pot[select - 1u][reg] : 0xFFu;
}

/* Everything here but the VIC-II's collision registers reads without side effects. */
static C64Byte io_peek(const C64Machine* m, C64Word address) {
    const unsigned page = (address >> 8) & 0x0Fu;
    const C64Byte open = m->vic.data_bus;

    if (page < 0x4) {
        return c64_vicii_peek(&m->vic, address);
    }
    if (page < 0x8) {
        if ((address & 0x1Fu) == 0x19u || (address & 0x1Fu) == 0x1Au) {
            return pot_value(m, (address & 0x1Fu) - 0x19u);
        }
        return c64_sid_read(&m->sid, address);
    }
    if (page < 0xC) {
        return (C64Byte)((open & 0xF0u) | m->color[address & (COLOR_RAM_SIZE - 1u)]);
    }
    if (page < 0xE) {
        C64Byte a;
        C64Byte b;
        machine_port_pins(m, page - 0xC, &a, &b);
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
        if (page == 0xC) {
            machine_update_light_pen(m);
        }
    }
}

/* ---- system bus, downstream of the processor port ---- */

C64Byte machine_peek_system(const C64Machine* m, C64Word address) {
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

C64Byte machine_bus_read(void* context, C64Word address, C64BusSource source) {
    C64Machine* m = context;
    const C64Byte value = machine_peek_system(m, address);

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
        } else if (address < 0xD800) {
            c64_sid_note_read(&m->sid, address, value);
        }
    }
    return value;
}

void machine_bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    C64Machine* m = context;

    if (source == C64_BUS_CPU) {
        note_access(m, C64_BUS_WRITE, address, value);
        /* Nothing drives the data lines for a write to the processor port, so RAM takes the byte
         * the VIC-II fetched earlier in the cycle. */
        if (address < 2) {
            value = m->vic.data_bus;
        }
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
// cppcheck-suppress constParameterPointer
C64Byte machine_vic_read(void* context, C64Word address) {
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
// cppcheck-suppress constParameterPointer
C64Byte machine_vic_cpu_bus(void* context) {
    const C64Machine* m = context;
    m6502_registers_t registers;

    (void)m6502_get_registers(&m->cpu, &registers);
    return c64_machine_peek(m, registers.pc);
}

// cppcheck-suppress constParameterPointer
C64Byte machine_vic_color(void* context, C64Word index) {
    const C64Machine* m = context;
    return m->color[index & (COLOR_RAM_SIZE - 1u)];
}

/* The PLA sees the port's pins, not the port. */
void machine_update_banking(C64Machine* m) {
    const C64Byte pins = c64_port_pins(m->port);
    m->lines.loram = (pins & 0x01u) != 0;
    m->lines.hiram = (pins & 0x02u) != 0;
    m->lines.charen = (pins & 0x04u) != 0;
}
