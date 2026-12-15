#ifndef C64_IO_KEYBOARD_H
#define C64_IO_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "C64Core.h"
#include "c64_types.h"

/* The keyboard matrix and the two joystick ports. They all sit on CIA 1's port lines. */
typedef struct C64Keyboard {
    uint64_t keys;         /* matrix keys held down, bit per C64Key */
    unsigned joysticks[2]; /* C64_JOY_* bits for ports 1 and 2 */
} C64Keyboard;

/* Releases every key and switch. */
void c64_keyboard_reset(C64Keyboard* keyboard);
/* RESTORE is not on the matrix, so it and unknown keys are ignored here. */
void c64_keyboard_set_key(C64Keyboard* keyboard, C64Key key, bool pressed);
/* port is 1 or 2; switches is a combination of C64_JOY_*. Unknown ports are ignored. */
void c64_keyboard_set_joystick(C64Keyboard* keyboard, unsigned port, unsigned switches);
/* The levels on CIA 1's ports A and B, given what the chip drives onto them. Port A selects
 * columns and port B reads rows; port 2's joystick is on port A and port 1's on port B. */
void c64_keyboard_pins(const C64Keyboard* keyboard, C64Byte driven_a, C64Byte driven_b, C64Byte* a,
                       C64Byte* b);

#endif
