#include "peripherals/drive1541.h"

#include <stdlib.h>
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
enum {
    VIA2_STEPPER = 0x03,
    VIA2_MOTOR = 0x04,
    VIA2_LED = 0x08,
    VIA2_WRITE_ENABLED = 0x10, /* the write-protect sensor: 1 with a disk that can be written */
    VIA2_DENSITY_SHIFT = 5,
    VIA2_SYNC = 0x80 /* low over a sync mark */
};

/* ---- the drive CPU's bus ---- */

static C64Byte drive_read(void* context, uint16_t address) {
    C64Drive1541* drive = context;

    if (address & 0x8000u) {
        drive->data_bus = drive->rom[address & (C64_DRIVE1541_ROM_SIZE - 1u)];
    } else if ((address & 0x1800u) == 0x0000u) {
        drive->data_bus = drive->ram[address & (C64_DRIVE1541_RAM_SIZE - 1u)];
    } else if ((address & 0x1800u) == 0x1800u) {
        drive->data_bus = c64_via_read(&drive->via[(address >> 10) & 1u], address & 0x0Fu);
    }
    /* Nothing answers elsewhere: the bus still holds the last byte it carried. */
    return drive->data_bus;
}

static void drive_write(void* context, uint16_t address, uint8_t value) {
    C64Drive1541* drive = context;

    drive->data_bus = value;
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

static C64Byte drive_read_for_cpu(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)kind;
    return drive_read(context, address);
}

static void drive_write_for_cpu(void* context, uint16_t address, uint8_t value,
                                m6502_access_kind_t kind) {
    (void)kind;
    drive_write(context, address, value);
}

// cppcheck-suppress constParameterCallback
static C64Byte drive_peek_for_cpu(void* context, uint16_t address) {
    return c64_drive_peek(context, address);
}

/* ---- the drive ---- */

/* A CPU in its power-on state. The library's defaults suit the drive: no VIC-II holds its RDY. */
static bool init_cpu(C64Drive1541* drive) {
    const m6502_bus_t bus = { .context = drive,
                              .read = drive_read_for_cpu,
                              .write = drive_write_for_cpu,
                              .peek = drive_peek_for_cpu };

    return m6502_init(&drive->cpu, &bus, NULL) == M6502_OK;
}

bool c64_drive_init(C64Drive1541* drive) {
    memset(drive, 0, sizeof *drive);
    return init_cpu(drive);
}

void c64_drive_shutdown(C64Drive1541* drive) {
    free(drive->disk);
    drive->disk = NULL;
}

void c64_drive_power_on(C64Drive1541* drive) {
    memset(drive->ram, 0, sizeof drive->ram);
    /* DOS starts out believing the head is on track 18, where it left it, and does not look for it
     * unless a read fails; the head starts there so the belief holds. */
    drive->half_track = 2u * (18u - 1u);
    drive->position = 0;
    drive->phase_offset = 2; /* track 18 at phase 0 */
}

void c64_drive_reset(C64Drive1541* drive) {
    /* Pin levels at reset: every line idle, which for CA1 (ATN, inverted) is low. */
    for (unsigned i = 0; i < 2; i++) {
        C64Via* via = &drive->via[i];

        via->in_a = via->in_b = 0xFF;
        via->ca1 = i == 1;
        via->ca2 = via->cb1 = via->cb2 = true;
        c64_via_reset(via);
    }
    drive->via[0].in_b = (C64Byte)(VIA1_OUTPUTS_FLOAT); /* nothing on the bus, device 8 */
    drive->countdown = 1;
    drive->sync = false;
    (void)init_cpu(drive); /* cannot fail: the same call succeeded in c64_drive_init */
    (void)m6502_reset(&drive->cpu);
}

/* ---- the mechanics under VIA 2 ---- */

unsigned c64_drive_track(const C64Drive1541* drive) {
    return (drive->half_track & 1u) == 0 ? drive->half_track / 2u + 1u : 0u;
}

static bool sensor_base(const C64Drive1541* drive) {
    return drive->disk == NULL || !drive->disk->write_protected;
}

static bool sensor_reads_writable(const C64Drive1541* drive) {
    return drive->sensor_hold_cycles != 0 ? drive->sensor_hold_value : sensor_base(drive);
}

/* After the disk changes the sensor first reads what the new state is not, then settles. */
static void flicker_sensor(C64Drive1541* drive) {
    drive->sensor_hold_cycles = C64_DRIVE1541_SENSOR_HOLD_CYCLES;
    drive->sensor_hold_value = !sensor_base(drive);
}

void c64_drive_set_disk_silently(C64Drive1541* drive, C64DriveDisk* disk) {
    free(drive->disk);
    drive->disk = disk;
}

void c64_drive_set_disk(C64Drive1541* drive, C64DriveDisk* disk) {
    c64_drive_set_disk_silently(drive, disk);
    flicker_sensor(drive);
}

void c64_drive_set_write_protected(C64Drive1541* drive, bool protect) {
    if (drive->disk != NULL && drive->disk->write_protected != protect) {
        drive->disk->write_protected = protect;
        flicker_sensor(drive);
    }
}

/* The head is a magnet pulled to the energized coil pair, so what matters is the phase relative to
 * where the head is: energizing the next phase pulls it half a track inward, the one before
 * outward, and two phases away goes nowhere. Track 18 starts at phase 0, which is what DOS powers
 * up believing. A head at a stop stays there however it is pulled, and DOS bumps to the stop with
 * more steps than it needs without keeping count: the stop takes up the extra steps, so the phase
 * it ends on is the phase the head has there, and the next step inward moves it. */
static unsigned head_phase(const C64Drive1541* drive) {
    return (drive->half_track + drive->phase_offset) & 3u;
}

static void step_head(C64Drive1541* drive, unsigned phase) {
    const unsigned delta = (phase - head_phase(drive)) & 3u;
    const unsigned before = c64_drive_track(drive);

    if (delta == 1 && drive->half_track < C64_DRIVE1541_MAX_HALF_TRACK) {
        drive->half_track++;
    } else if (delta == 3 && drive->half_track > 0) {
        drive->half_track--;
    } else if (delta != 2) {
        drive->phase_offset = (phase - drive->half_track) & 3u; /* against a stop */
    }
    if (drive->disk != NULL && before != 0 && c64_drive_track(drive) != 0 &&
        c64_drive_track(drive) <= C64_GCR_MAX_TRACKS && before <= C64_GCR_MAX_TRACKS) {
        /* The disk keeps turning under the head: stay at the same part of the circle. */
        const unsigned old_length = drive->disk->length[before - 1];
        const unsigned new_length = drive->disk->length[c64_drive_track(drive) - 1];

        if (old_length != 0 && new_length != 0) {
            drive->position = (unsigned)((uint64_t)drive->position * new_length / old_length);
        }
    }
}

/* The head has a new byte. Reading it, or writing the one the CPU put on port A; either way the
 * drive hardware tells the CPU it is ready for the next. Returns whether that pulls SO low. */
static bool next_byte(C64Drive1541* drive, unsigned zone, bool writing) {
    C64Via* const via = &drive->via[1];
    C64DriveDisk* const disk = drive->disk;
    const unsigned track = c64_drive_track(drive);
    /* A track holds bytes at one density: its length says which. Past the image the surface is
     * blank, and takes whatever density it is written at. */
    const unsigned turn_bytes = 200000u / c64_gcr_cycles_per_byte(zone);
    const bool on_surface = disk != NULL && track != 0 && track <= C64_GCR_MAX_TRACKS;

    if (on_surface && writing && track > disk->tracks && !disk->write_protected) {
        disk->length[track - 1] = (uint16_t)turn_bytes;
    }
    const bool over_data = on_surface && disk->length[track - 1] == turn_bytes;
    C64Byte value = 0;
    bool ready = true;

    if (over_data) {
        const unsigned length = disk->length[track - 1];

        if (drive->position >= length) {
            drive->position = 0;
        }
        if (writing && !disk->write_protected) {
            value = c64_via_pins_a(via);
            disk->gcr[track - 1][drive->position] = value;
            disk->dirty[track - 1] = true;
            disk->modified = true;
            drive->sync = false;
        } else {
            const uint8_t* const gcr = disk->gcr[track - 1];
            const unsigned next = drive->position + 1 >= length ? 0 : drive->position + 1;
            const unsigned previous = drive->position == 0 ? length - 1 : drive->position - 1;

            value = gcr[drive->position];
            /* Valid GCR has no more than eight 1 bits in a row, which can make a single $FF byte
             * in the data; a sync is ten or more, so it is two $FF bytes or more. It has no bytes
             * to hand over. */
            ready = value != 0xFF || (gcr[previous] != 0xFF && gcr[next] != 0xFF);
            /* The sync flag drops at the first zero bit after the ones, which is the start of the
             * byte after the last $FF: a byte-time before that byte is ready, and DOS counts on the
             * gap to clear its V flag between the two. */
            drive->sync = value == 0xFF && gcr[next] == 0xFF;
        }
        drive->position = drive->position + 1 >= length ? 0 : drive->position + 1;
    } else {
        drive->sync = false; /* no disk, between tracks or at the wrong speed: noise, no marks */
    }
    via->in_a = value;
    if (ready) {
        c64_via_set_ca1(via, false); /* byte ready: a falling edge for one cycle */
        return c64_via_ca2_pin(via);
    }
    return false;
}

/* Returns whether SO falls in this cycle. */
static bool run_mechanics(C64Drive1541* drive) {
    C64Via* const via = &drive->via[1];
    /* Only what the VIA drives counts: a pin left as an input does nothing here. */
    const C64Byte driven = (C64Byte)(via->orb & via->ddrb);
    const unsigned zone = (driven >> VIA2_DENSITY_SHIFT) & 3u;
    bool so_falls = false;

    c64_via_set_ca1(via, true); /* ends the byte-ready pulse */
    if (drive->sensor_hold_cycles != 0) {
        drive->sensor_hold_cycles--;
    }
    if ((driven & VIA2_STEPPER) != head_phase(drive)) {
        step_head(drive, driven & VIA2_STEPPER);
    }
    if ((driven & VIA2_MOTOR) != 0 && --drive->countdown == 0) {
        drive->countdown = c64_gcr_cycles_per_byte(zone);
        so_falls = next_byte(drive, zone, !c64_via_cb2_pin(via));
    }
    via->in_b = (C64Byte)(0xFF & (drive->sync ? ~VIA2_SYNC : 0xFF) &
                          (sensor_reads_writable(drive) ? 0xFF : ~VIA2_WRITE_ENABLED));
    return so_falls;
}

void c64_drive_tick(C64Drive1541* drive, uint8_t bus_lines) {
    C64Via* const bus_via = &drive->via[0];
    C64Via* const disk_via = &drive->via[1];
    const bool atn = (bus_lines & C64_IEC_ATN) != 0;

    bus_via->in_b =
        (C64Byte)(VIA1_OUTPUTS_FLOAT | ((bus_lines & C64_IEC_DATA) ? VIA1_DATA_IN : 0) |
                  ((bus_lines & C64_IEC_CLK) ? VIA1_CLK_IN : 0) | (atn ? VIA1_ATN_IN : 0));
    c64_via_set_ca1(bus_via, atn);
    const bool so_falls = run_mechanics(drive);
    m6502_tick_result_t result;

    c64_via_tick(bus_via);
    c64_via_tick(disk_via);
    (void)m6502_set_irq_line(&drive->cpu, c64_via_irq(bus_via) || c64_via_irq(disk_via));
    /* SO is read at the start of the cycle it falls in, so the line is asserted for this tick only. */
    (void)m6502_set_so_line(&drive->cpu, so_falls);
    (void)m6502_tick(&drive->cpu, NULL, &result);
    (void)m6502_set_so_line(&drive->cpu, false);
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
