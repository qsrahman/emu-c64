#ifndef C64_IO_VIA_H
#define C64_IO_VIA_H

#include <stdbool.h>
#include <stdint.h>

#include "c64_types.h"
#include "core/state_io.h"

/* The 6522 VIA, run one CPU cycle at a time. The 1541 has two of them. Timing is to the cycle,
 * not the half cycle: a timer loaded with N sets its flag N+2 cycles after the write, and a
 * free-running one has a period of N+2.
 *
 * Not modeled: the shift register. The 1541 does not use it, so the register keeps what is
 * written to it and nothing shifts, sets its flag or drives CB1 and CB2. */

typedef struct C64Via {
    C64Byte orb, ora;
    C64Byte ddrb, ddra;
    uint16_t t1_counter, t1_latch;
    uint16_t t2_counter;
    C64Byte t2_latch; /* the low byte; T2's high byte is written straight to the counter */
    C64Byte sr, acr, pcr, ifr, ier;
    bool t1_armed;  /* a one-shot that has not fired yet; a free-running timer is always armed */
    bool t1_reload; /* underflowed in the last cycle, so this one loads the latch */
    bool t1_out;    /* the level T1 puts on PB7 */
    bool t2_armed;
    bool t2_held;   /* loaded in the last cycle, so it does not count in this one */
    bool t2_reload; /* T2's low byte underflowed and reloads, as the shifter's clock */
    bool t2_pulses; /* T2 counts PB6 pulses: the ACR bit, a cycle late */
    /* What the outside world holds on the pins. The system sets them before each tick; whatever
     * a pin is driven to, a line that something else pulls low reads low. */
    C64Byte in_a, in_b;
    bool ca1, ca2, cb1, cb2; /* input levels */
    C64Byte latch_a, latch_b;
    bool ca2_out, cb2_out; /* the levels the chip drives when CA2 or CB2 is an output */
    bool ca2_pulse, cb2_pulse;
    bool prev_pb6;
} C64Via;

void c64_via_reset(C64Via* via);
void c64_via_tick(C64Via* via);

/* What the chip puts on its pins: inputs float high. For the lines that are outputs only; the
 * system combines it with whatever else is on the line. */
C64Byte c64_via_pins_a(const C64Via* via);
C64Byte c64_via_pins_b(const C64Via* via);
bool c64_via_ca2_pin(const C64Via* via);
bool c64_via_cb2_pin(const C64Via* via);

/* The control lines are edge-sensitive, so a change is applied as it happens, not sampled. */
void c64_via_set_ca1(C64Via* via, bool level);
void c64_via_set_ca2(C64Via* via, bool level);
void c64_via_set_cb1(C64Via* via, bool level);
void c64_via_set_cb2(C64Via* via, bool level);

/* The interrupt output: asserted when an enabled flag is set. */
bool c64_via_irq(const C64Via* via);

/* reg is mirrored every 16 bytes. peek has no side effects. */
C64Byte c64_via_peek(const C64Via* via, unsigned reg);
C64Byte c64_via_read(C64Via* via, unsigned reg);
void c64_via_write(C64Via* via, unsigned reg, C64Byte value);

/* Save states, as for the CIA: the load fills *via, which must be a copy of the live chip, and
 * returns false if the bytes are not a state the chip can be in. */
void c64_via_save_state(const C64Via* via, C64StateWriter* writer);
bool c64_via_load_state(C64Via* via, C64StateReader* reader);
/* The one-cycle delays of the timers, which the drive section saves at its end from its version 3.
 * c64_via_load_state sets them for a state without them, so this is called after it. */
void c64_via_save_delays(const C64Via* via, C64StateWriter* writer);
void c64_via_load_delays(C64Via* via, C64StateReader* reader);

#endif
