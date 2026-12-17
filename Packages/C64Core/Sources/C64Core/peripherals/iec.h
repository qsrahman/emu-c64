#ifndef C64_PERIPHERALS_IEC_H
#define C64_PERIPHERALS_IEC_H

#include <stdint.h>

/* The serial (IEC) bus: three open-collector lines shared by the computer and the drives. Each
 * line is high unless something pulls it low, and every participant sees the result of all of them,
 * its own pull included. Nothing here knows what drives the lines; the computer's CIA 2 and the
 * drive's VIA each set what they pull and read what is on the bus.
 *
 * A line is a bit in a mask, set when the line is low (asserted). */
enum { C64_IEC_ATN = 0x01, C64_IEC_CLK = 0x02, C64_IEC_DATA = 0x04 };

/* Who can pull. Only one drive so far (device 8). */
typedef enum C64IecParticipant {
    C64_IEC_COMPUTER,
    C64_IEC_DRIVE,
    C64_IEC_PARTICIPANTS
} C64IecParticipant;

typedef struct C64IecBus {
    uint8_t pulled[C64_IEC_PARTICIPANTS]; /* the lines each one holds low */
} C64IecBus;

static inline void c64_iec_reset(C64IecBus* bus) {
    for (unsigned i = 0; i < C64_IEC_PARTICIPANTS; i++) {
        bus->pulled[i] = 0;
    }
}

/* Sets everything the participant is pulling; it replaces what it pulled before. */
static inline void c64_iec_pull(C64IecBus* bus, C64IecParticipant who, uint8_t lines) {
    bus->pulled[who] = (uint8_t)(lines & (C64_IEC_ATN | C64_IEC_CLK | C64_IEC_DATA));
}

/* The lines that are low: those pulled by anyone. */
static inline uint8_t c64_iec_lines(const C64IecBus* bus) {
    uint8_t lines = 0;

    for (unsigned i = 0; i < C64_IEC_PARTICIPANTS; i++) {
        lines |= bus->pulled[i];
    }
    return lines;
}

#endif
