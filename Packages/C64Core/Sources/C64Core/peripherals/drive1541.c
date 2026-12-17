#include "peripherals/drive1541.h"

#include <string.h>

#include "peripherals/iec.h"

/* VIA 1 port B bits. */
enum {
    VIA1_DATA_IN = 0x01,
    VIA1_DATA_OUT = 0x02,
    VIA1_CLK_IN = 0x04,
    VIA1_CLK_OUT = 0x08,
    VIA1_ATNA = 0x10,
    VIA1_ATN_IN = 0x80,
    VIA1_OUTPUTS_FLOAT = VIA1_DATA_OUT | VIA1_CLK_OUT | VIA1_ATNA
};

/* VIA 2 port B bits. */
enum { VIA2_MOTOR = 0x04, VIA2_LED = 0x08 };

/* ---- the drive CPU's bus ---- */

static C64Byte drive_read(void* context, uint16_t address) {
    C64Drive1541* drive = context;

    if (address & 0x8000u) {
        return drive->rom[address & (C64_DRIVE1541_ROM_SIZE - 1u)];
    }
    switch (address & 0x1800u) {
        case 0x0000u:
            return drive->ram[address & (C64_DRIVE1541_RAM_SIZE - 1u)];
        case 0x1800u:
            return c64_via_read(&drive->via[(address >> 10) & 1u], address & 0x0Fu);
        default:
            return 0;
    }
}

static void drive_write(void* context, uint16_t address, uint8_t value) {
    C64Drive1541* drive = context;

    if (address & 0x8000u) {
        return; /* ROM */
    }
    switch (address & 0x1800u) {
        case 0x0000u:
            drive->ram[address & (C64_DRIVE1541_RAM_SIZE - 1u)] = value;
            break;
        case 0x1800u:
            c64_via_write(&drive->via[(address >> 10) & 1u], address & 0x0Fu, value);
            break;
        default:
            break;
    }
}

C64Byte c64_drive_peek(const C64Drive1541* drive, C64Word address) {
    if (address & 0x8000u) {
        return drive->rom[address & (C64_DRIVE1541_ROM_SIZE - 1u)];
    }
    switch (address & 0x1800u) {
        case 0x0000u:
            return drive->ram[address & (C64_DRIVE1541_RAM_SIZE - 1u)];
        case 0x1800u:
            return c64_via_peek(&drive->via[(address >> 10) & 1u], address & 0x0Fu);
        default:
            return 0;
    }
}

// cppcheck-suppress constParameterCallback
static C64Byte drive_peek_for_cpu(void* context, uint16_t address) {
    return c64_drive_peek(context, address);
}

/* ---- the drive ---- */

bool c64_drive_init(C64Drive1541* drive) {
    const M6502Bus bus = { drive_read, drive_write, drive_peek_for_cpu, drive };

    memset(drive, 0, sizeof *drive);
    drive->cpu = m6502_create(&bus);
    return drive->cpu != NULL;
}

void c64_drive_shutdown(C64Drive1541* drive) {
    m6502_destroy(drive->cpu);
    drive->cpu = NULL;
}

void c64_drive_reset(C64Drive1541* drive) {
    static const M6502State cold = { 0 };

    /* Pin levels at reset: every line idle, which for CA1 (ATN, inverted) is low. */
    for (unsigned i = 0; i < 2; i++) {
        C64Via* via = &drive->via[i];

        via->in_a = via->in_b = 0xFF;
        via->ca1 = i == 1;
        via->ca2 = via->cb1 = via->cb2 = true;
        c64_via_reset(via);
    }
    drive->via[0].in_b = (C64Byte)(VIA1_OUTPUTS_FLOAT); /* nothing on the bus, device 8 */
    m6502_set_state(drive->cpu, &cold);
    m6502_reset(drive->cpu);
}

void c64_drive_tick(C64Drive1541* drive, uint8_t bus_lines) {
    C64Via* const bus_via = &drive->via[0];
    C64Via* const disk_via = &drive->via[1];
    const bool atn = (bus_lines & C64_IEC_ATN) != 0;

    bus_via->in_b =
        (C64Byte)(VIA1_OUTPUTS_FLOAT | ((bus_lines & C64_IEC_DATA) ? VIA1_DATA_IN : 0) |
                  ((bus_lines & C64_IEC_CLK) ? VIA1_CLK_IN : 0) | (atn ? VIA1_ATN_IN : 0));
    c64_via_set_ca1(bus_via, atn);
    /* No disk yet: nothing is under the head, no sync mark, the disk reads as unprotected. */
    disk_via->in_a = 0xFF;
    disk_via->in_b = 0xFF;

    c64_via_tick(bus_via);
    c64_via_tick(disk_via);
    m6502_set_irq(drive->cpu, c64_via_irq(bus_via) || c64_via_irq(disk_via));
    m6502_tick(drive->cpu);
}

uint8_t c64_drive_pulled_lines(const C64Drive1541* drive, uint8_t bus_lines) {
    const C64Byte pins = c64_via_pins_b(&drive->via[0]);
    const bool atn = (bus_lines & C64_IEC_ATN) != 0;
    const bool atna = (pins & VIA1_ATNA) != 0;
    uint8_t pulled = 0;

    if (pins & VIA1_CLK_OUT) {
        pulled |= C64_IEC_CLK;
    }
    if ((pins & VIA1_DATA_OUT) || atn != atna) {
        pulled |= C64_IEC_DATA;
    }
    return pulled;
}

bool c64_drive_led(const C64Drive1541* drive) {
    const C64Via* via = &drive->via[1];
    return (via->ddrb & VIA2_LED) != 0 && (via->orb & VIA2_LED) != 0;
}

bool c64_drive_motor(const C64Drive1541* drive) {
    const C64Via* via = &drive->via[1];
    return (via->ddrb & VIA2_MOTOR) != 0 && (via->orb & VIA2_MOTOR) != 0;
}
