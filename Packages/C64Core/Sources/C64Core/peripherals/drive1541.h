#ifndef C64_PERIPHERALS_DRIVE1541_H
#define C64_PERIPHERALS_DRIVE1541_H

#include <stdbool.h>
#include <stdint.h>

#include "C64Core.h"
#include "c64_types.h"
#include "io/via.h"
#include "m6502.h"
#include "peripherals/drivedisk.h"

/* The 1541 as a computer of its own: a 6502 at 1 MHz with 2 KiB of RAM, 16 KiB of ROM holding
 * its DOS, and two VIAs. VIA 1 ($1800) is the serial bus port and VIA 2 ($1C00) the disk
 * controller. This file is the part of the drive that exists without a disk: the CPU, the memory
 * map, the VIAs and their wiring to the bus, and the mechanics under VIA 2: the motor, the stepper
 * that moves the head, the disk turning at 300 rpm and the head reading or writing its bytes.
 *
 * Address map (the address lines that are not decoded make mirrors):
 *   $0000-$07FF  RAM, mirrored at $2000-$27FF and so on through $7FFF
 *   $1800-$1BFF  VIA 1, its 16 registers repeating
 *   $1C00-$1FFF  VIA 2
 *   $C000-$FFFF  ROM, mirrored at $8000-$BFFF
 *   everything else is unconnected and reads as zero. */

#define C64_DRIVE1541_RAM_SIZE 2048u
#define C64_DRIVE1541_CLOCK_HZ 1000000u

#define C64_DRIVE1541_MAX_HALF_TRACK (2u * C64_GCR_MAX_TRACKS + 1u)
/* The write-protect sensor flickers for this long when the disk changes: a few times the 10 ms DOS
 * looks at it. */
#define C64_DRIVE1541_SENSOR_HOLD_CYCLES 300000u

typedef struct C64Drive1541 {
    M6502* cpu; /* owned */
    C64Byte ram[C64_DRIVE1541_RAM_SIZE];
    C64Byte rom[C64_DRIVE1541_ROM_SIZE];
    C64Via via[2];
    C64Byte data_bus; /* the last byte on the drive CPU's bus */

    C64DriveDisk* disk; /* owned; NULL with no disk in */
    /* The mechanics. The head sits on a half track (0 is track 1, 2 is track 2) and stays there
     * until the stepper phase changes; a disk reads only on whole tracks. The byte under the head
     * changes every `cycles_per_byte` cycles while the motor runs. */
    unsigned half_track;
    unsigned phase_offset; /* the stepper phase of the head is (half_track + offset) mod 4 */
    unsigned position;     /* the byte of the track under the head */
    unsigned countdown;    /* cycles until the head has the next byte */
    bool sync;             /* the head is over a sync mark */
    /* The write-protect sensor reads wrong for a while after the disk changes, as it does while
     * a disk is slid in, because that is how DOS notices a new disk. */
    unsigned sensor_hold_cycles;
    bool sensor_hold_value;
} C64Drive1541;

/* Puts a disk in, replacing and freeing any there was; the drive owns it from here. NULL takes the
 * disk out. The write-protect sensor flickers so DOS sees the change. */
void c64_drive_set_disk(C64Drive1541* drive, C64DriveDisk* disk);
/* The same without the flicker, for a state that brings its own sensor state. */
void c64_drive_set_disk_silently(C64Drive1541* drive, C64DriveDisk* disk);
/* Protects or unprotects the disk that is in, with the same flicker. */
void c64_drive_set_write_protected(C64Drive1541* drive, bool protect);
/* The track under the head, counted from 1, or 0 between tracks. */
unsigned c64_drive_track(const C64Drive1541* drive);

/* Creates the CPU. Returns false if memory ran out. Pair with c64_drive_shutdown. The ROM is
 * filled in by the owner before c64_drive_reset. */
bool c64_drive_init(C64Drive1541* drive);
void c64_drive_shutdown(C64Drive1541* drive);

/* The reset line: resets the VIAs and the CPU. The RAM keeps what it had. */
void c64_drive_reset(C64Drive1541* drive);
/* Power on: clears the RAM and puts the head on track 18. The disk, if any, stays. */
void c64_drive_power_on(C64Drive1541* drive);

/* One cycle of the drive's 1 MHz clock. bus_lines is what is on the serial bus (a C64_IEC_ mask
 * of the lines that are low), as it was before this cycle.
 *
 * Wiring of VIA 1's port B, which the drive's DOS programs: bit 0 DATA IN, 1 DATA OUT, 2 CLK IN,
 * 3 CLK OUT, 4 ATNA, 5-6 device number (both low: 8), 7 ATN IN. The inputs are inverted, so a 1
 * means the line is low, and so is CA1: it is ATN. A 1 in DATA OUT or CLK OUT pulls that line low.
 * ATNA is the drive's acknowledgment of ATN: whenever ATN being low and ATNA differ, a gate pulls
 * DATA low without the CPU's help, which is how a host finds out that a device is there.
 *
 * VIA 2's port B: bits 0-1 the stepper phase, 2 the motor, 3 the LED, 4 write-protect sense (1
 * when a disk is in and not protected), 5-6 the density (the speed zone: 3 for tracks 1-17 down to
 * 0 for 31-35), and 7 SYNC (0 while the head is over a sync mark). Port A carries the byte under
 * the head, with CA1 falling when a new one is ready and, while CA2 is high, the CPU's SO pin
 * sets V; CB2 low means writing. */
void c64_drive_tick(C64Drive1541* drive, uint8_t bus_lines);

/* The lines the drive is pulling low, given the bus as above (ATN decides the gate). Call after
 * c64_drive_tick. */
uint8_t c64_drive_pulled_lines(const C64Drive1541* drive, uint8_t bus_lines);

/* The front panel, from VIA 2's port B: the LED is bit 3 and the motor bit 2, both active high,
 * and each counts only while the bit is an output. */
bool c64_drive_led(const C64Drive1541* drive);
bool c64_drive_motor(const C64Drive1541* drive);

/* The drive's memory as the CPU sees it, without side effects. */
C64Byte c64_drive_peek(const C64Drive1541* drive, C64Word address);

#endif
