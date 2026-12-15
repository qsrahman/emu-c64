#include "io/keyboard.h"

/* The matrix keys are the C64Key values before RESTORE, one bit each. */
_Static_assert(C64_KEY_RESTORE <= 64, "the matrix keys fit in 64 bits");

void c64_keyboard_reset(C64Keyboard* keyboard) {
    keyboard->keys = 0;
    keyboard->joysticks[0] = keyboard->joysticks[1] = 0;
}

void c64_keyboard_set_key(C64Keyboard* keyboard, C64Key key, bool pressed) {
    if ((unsigned)key >= C64_KEY_RESTORE) {
        return;
    }
    if (pressed) {
        keyboard->keys |= 1ull << (unsigned)key;
    } else {
        keyboard->keys &= ~(1ull << (unsigned)key);
    }
}

void c64_keyboard_set_joystick(C64Keyboard* keyboard, unsigned port, unsigned switches) {
    if (port == 1 || port == 2) {
        keyboard->joysticks[port - 1] = switches & 0x1Fu;
    }
}

/* A pressed key joins one line of each port, so a low level spreads through every pressed key
 * that touches it, which reproduces ghosting. */
void c64_keyboard_pins(const C64Keyboard* keyboard, C64Byte driven_a, C64Byte driven_b, C64Byte* a,
                       C64Byte* b) {
    unsigned lines_a = driven_a & ~keyboard->joysticks[1];
    unsigned lines_b = driven_b & ~keyboard->joysticks[0];
    bool changed = keyboard->keys != 0;

    while (changed) {
        changed = false;
        for (unsigned key = 0; key < 64; key++) {
            if ((keyboard->keys & (1ull << key)) == 0) {
                continue;
            }
            const unsigned bit_a = 1u << (key / 8);
            const unsigned bit_b = 1u << (key % 8);
            if (((lines_a & bit_a) == 0) != ((lines_b & bit_b) == 0)) {
                lines_a &= ~bit_a;
                lines_b &= ~bit_b;
                changed = true;
            }
        }
    }
    *a = (C64Byte)lines_a;
    *b = (C64Byte)lines_b;
}
