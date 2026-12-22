#ifndef C64_IO_CIA_H
#define C64_IO_CIA_H

#include <stdbool.h>
#include <stdint.h>

#include "c64_types.h"
#include "core/state_io.h"

/* The 6526 CIA, run one CPU cycle at a time. The timers follow Wolfgang Lorenz's description of
 * the chip's internal delays ("A Software Model of the CIA6526"): a started timer counts two
 * cycles later, a reload costs a cycle, and the interrupt line falls one cycle after the flag. */

/* One timer. The *_pipe fields are shift registers: bit n is a request made n cycles ago. */
typedef struct C64CiaTimer {
    uint16_t counter;
    uint16_t latch;
    C64Byte control;
    unsigned count_pipe;
    unsigned load_pipe;
    bool oneshot_pipe;
    bool toggle; /* for output on port B */
    bool pulse;  /* underflowed in the last cycle */
} C64CiaTimer;

/* Time of day in BCD: tenths, seconds, minutes, hours (bit 7 is PM). */
typedef struct C64CiaClock {
    C64Byte time[4];
    C64Byte alarm[4];
    C64Byte latch[4];
    bool latched;         /* reading the hours freezes what is read until the tenths are read */
    bool stopped;         /* writing the hours stops the clock until the tenths are written */
    unsigned cycles;      /* until the next mains tick */
    unsigned mains_ticks; /* toward the next tenth */
    unsigned cycles_per_tick;
} C64CiaClock;

typedef struct C64Cia {
    C64Byte port_a, port_b; /* output latches */
    C64Byte ddr_a, ddr_b;
    C64CiaTimer a, b;
    C64CiaClock clock;
    C64Byte serial;
    unsigned serial_left; /* half cycles of CNT the byte still needs; 17 with one loaded behind */
    bool serial_pending;  /* a byte written and not yet taken into the shift register */
    unsigned serial_pipe; /* the serial flag is on its way */
    bool serial_write;    /* a byte was written in the last cycle */
    unsigned serial_edge; /* what the last timer A underflow asks of CNT in the next cycle */
    bool cnt;             /* the level the chip drives CNT to */
    unsigned cnt_history; /* bit n is that level n cycles ago */
    bool serial_cut;      /* turned to input in mid bit: the flag rises on turning back */
    C64Byte flags;        /* ICR data */
    C64Byte mask;         /* ICR mask */
    unsigned irq_pipe;
    bool irq;
    bool icr_read; /* in the last cycle, which on the 6526 loses a timer B flag set in this one */
} C64Cia;

/* cycles_per_mains_tick drives the time of day: the CPU clock over 50 or 60 Hz. */
void c64_cia_init(C64Cia* cia, unsigned cycles_per_mains_tick);
void c64_cia_reset(C64Cia* cia);
void c64_cia_tick(C64Cia* cia);

/* What the chip puts on its port pins: inputs float high. Outside circuits can only pull lines
 * low, so a pin reads as this AND whatever else is on the line. */
C64Byte c64_cia_output_a(const C64Cia* cia);
C64Byte c64_cia_output_b(const C64Cia* cia);

/* reg is mirrored every 16 bytes. pins_a and pins_b are the levels on the port lines. peek has no
 * side effects; read acknowledges interrupts and latches the clock as the chip does. */
C64Byte c64_cia_peek(const C64Cia* cia, unsigned reg, C64Byte pins_a, C64Byte pins_b);
C64Byte c64_cia_read(C64Cia* cia, unsigned reg, C64Byte pins_a, C64Byte pins_b);
void c64_cia_write(C64Cia* cia, unsigned reg, C64Byte value);

#define C64_CIA_STATE_VERSION 3

/* Save states. Only the chip's state is written: the mains tick length belongs to the machine
 * model. The load fills *cia, which must be a copy of the live chip, and returns false if the
 * bytes are not a state this chip can be in; *cia is then not to be used. version is the section's,
 * C64_CIA_STATE_VERSION or an older one. */
void c64_cia_save_state(const C64Cia* cia, C64StateWriter* writer);
bool c64_cia_load_state(C64Cia* cia, C64StateReader* reader, uint16_t version);

#endif
