/* Boots real firmware to BASIC and runs a command, for PAL and NTSC. The ROMs are the user's:
 * nothing here is committed. Usage: c64_boot ROM_DIRECTORY */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine/machine.h"
#include "roms.h"

#define SCREEN 0x0400u
#define COLUMNS 40
#define ROWS 25
/* Where the KERNAL editor looks for typed characters. */
#define KEY_BUFFER 0x0277u
#define KEY_COUNT 0x00C6u
#define BOOT_CYCLES 3000000u /* about three seconds */

/* Screen codes for the characters BASIC prints here. */
static void screen_row(const C64Machine* machine, int row, char out[COLUMNS + 1]) {
    for (int column = 0; column < COLUMNS; column++) {
        const int code =
            c64_machine_peek(machine, (C64Word)(SCREEN + (unsigned)(row * COLUMNS + column))) &
            0x7F;
        int ascii = '?';

        if (code >= 1 && code <= 26) {
            ascii = 'A' + code - 1;
        } else if (code >= 32 && code <= 63) {
            ascii = code; /* digits and punctuation match ASCII */
        }
        out[column] = (char)ascii;
    }
    out[COLUMNS] = '\0';
}

/* The first row containing text at or after from, or -1. */
static int find_row(const C64Machine* machine, const char* text, int from) {
    for (int row = from; row < ROWS; row++) {
        char line[COLUMNS + 1];
        screen_row(machine, row, line);
        if (strstr(line, text) != NULL) {
            return row;
        }
    }
    return -1;
}

static void run(C64Machine* machine, unsigned cycles) {
    C64Error error = { 0 };
    (void)c64_machine_run_cycles(machine, cycles, &error);
}

/* Presses and releases one key, long enough for the KERNAL's 60 Hz scan to see each state. */
static void tap(C64Machine* machine, C64Key key) {
    c64_machine_set_key(machine, key, true);
    run(machine, 60000);
    c64_machine_set_key(machine, key, false);
    run(machine, 60000);
}

/* Types a command on the keyboard matrix, so that CIA 1, its timer interrupt and the KERNAL's
 * scan all have to work. */
static int type_on_keyboard(C64Machine* machine) {
    static const C64Key keys[] = { C64_KEY_P, C64_KEY_R,        C64_KEY_I, C64_KEY_N,     C64_KEY_T,
                                   C64_KEY_9, C64_KEY_ASTERISK, C64_KEY_9, C64_KEY_RETURN };

    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        tap(machine, keys[i]);
    }
    run(machine, 500000);
    return find_row(machine, " 81 ", 0) >= 0;
}

/* RUN/STOP with RESTORE is a warm start: the NMI handler restores the colors. */
static int stop_and_restore(C64Machine* machine) {
    c64_machine_poke(machine, 0xD020, 2);
    c64_machine_set_key(machine, C64_KEY_RUN_STOP, true);
    run(machine, 60000);
    tap(machine, C64_KEY_RESTORE);
    c64_machine_set_key(machine, C64_KEY_RUN_STOP, false);
    run(machine, BOOT_CYCLES / 3);
    return (c64_machine_peek(machine, 0xD020) & 0x0F) == 14;
}

static int boot(C64VideoStandard standard, const char* directory) {
    static const char command[] = "PRINT 6*7\r";
    const C64MachineModel model = { standard, C64_SID_6581 };
    const char* name = standard == C64_VIDEO_PAL ? "PAL" : "NTSC";
    C64Machine* machine = NULL;
    C64Error error = { 0 };
    int ready;
    int passed = 0;

    if (c64_machine_create(&model, &machine, &error) != C64_RESULT_OK ||
        !load_roms(machine, directory) || c64_machine_power_on(machine, &error) != C64_RESULT_OK ||
        c64_machine_run_cycles(machine, BOOT_CYCLES, &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "%s: %s\n", name, error.message);
        c64_machine_destroy(machine);
        return 0;
    }
    ready = find_row(machine, "READY.", 0);
    if (ready >= 0 && find_row(machine, "BASIC BYTES FREE", 0) >= 0) {
        for (unsigned i = 0; i < sizeof command - 1; i++) {
            c64_machine_poke(machine, (C64Word)(KEY_BUFFER + i), (C64Byte)command[i]);
        }
        c64_machine_poke(machine, KEY_COUNT, (C64Byte)(sizeof command - 1));
        (void)c64_machine_run_cycles(machine, BOOT_CYCLES, &error);
        passed = find_row(machine, " 42 ", ready + 1) >= 0;
        passed = passed && type_on_keyboard(machine) && stop_and_restore(machine);
    }
    for (int row = 0; row < 12; row++) {
        char line[COLUMNS + 1];
        screen_row(machine, row, line);
        (void)printf("  |%s|\n", line);
    }
    (void)printf("%s: %s\n", name, passed ? "booted to BASIC and ran a command" : "FAILED");
    c64_machine_destroy(machine);
    return passed;
}

int main(int argc, char** argv) {
    int passed;

    if (argc != 2) {
        (void)fprintf(stderr, "usage: c64_boot ROM_DIRECTORY\n");
        return EXIT_FAILURE;
    }
    passed = boot(C64_VIDEO_PAL, argv[1]);
    passed = boot(C64_VIDEO_NTSC, argv[1]) && passed;
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
