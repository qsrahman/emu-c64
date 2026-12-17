#ifndef C64_PERIPHERALS_DRIVE1541_H
#define C64_PERIPHERALS_DRIVE1541_H

#include <stdbool.h>
#include <stdint.h>

#include "C64Core.h"
#include "c64_types.h"
#include "io/via.h"
#include "m6502.h"

/* The 1541 as a computer of its own: a 6502 at 1 MHz with 2 KiB of RAM, 16 KiB of ROM holding
 * its DOS, and two VIAs. VIA 1 ($1800) is the serial bus port and VIA 2 ($1C00) the disk
 * controller. This file is the part of the drive that exists without a disk: the CPU, the memory
 * map, the VIAs and their wiring to the bus. The disk side is still the placeholder described at
 * c64_drive_tick.
 *
 * Address map (the address lines that are not decoded make mirrors):
 *   $0000-$07FF  RAM, mirrored at $2000-$27FF and so on through $7FFF
 *   $1800-$1BFF  VIA 1, its 16 registers repeating
 *   $1C00-$1FFF  VIA 2
 *   $C000-$FFFF  ROM, mirrored at $8000-$BFFF
 *   everything else is unconnected and reads as zero. */

#define C64_DRIVE1541_RAM_SIZE 2048u
#define C64_DRIVE1541_CLOCK_HZ 1000000u

typedef struct C64Drive1541 {
    M6502* cpu; /* owned */
    C64Byte ram[C64_DRIVE1541_RAM_SIZE];
    C64Byte rom[C64_DRIVE1541_ROM_SIZE];
    C64Via via[2];
} C64Drive1541;

/* Creates the CPU. Returns false if memory ran out. Pair with c64_drive_shutdown. The ROM is
 * filled in by the owner before c64_drive_reset. */
bool c64_drive_init(C64Drive1541* drive);
void c64_drive_shutdown(C64Drive1541* drive);

/* The reset line: resets the VIAs and the CPU. The RAM keeps what it had. */
void c64_drive_reset(C64Drive1541* drive);

/* One cycle of the drive's 1 MHz clock. bus_lines is what is on the serial bus (a C64_IEC_ mask
 * of the lines that are low), as it was before this cycle.
 *
 * Wiring of VIA 1's port B, which the drive's DOS programs: bit 0 DATA IN, 1 DATA OUT, 2 CLK IN,
 * 3 CLK OUT, 4 ATNA, 5-6 device number (both low: 8), 7 ATN IN. The inputs are inverted, so a 1
 * means the line is low, and so is CA1: it is ATN. A 1 in DATA OUT or CLK OUT pulls that line low.
 * ATNA is the drive's acknowledgment of ATN: whenever ATN being low and ATNA differ, a gate pulls
 * DATA low without the CPU's help, which is how a host finds out that a device is there.
 *
 * Placeholder until the disk mechanics exist: VIA 2 reads as an idle drive with no sync mark. */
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
