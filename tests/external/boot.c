/* Boots real firmware to BASIC and runs a command, for PAL and NTSC. The ROMs are the user's:
 * nothing here is committed. Usage: c64_boot ROM_DIRECTORY */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine/machine.h"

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

static int load(C64Machine* machine, C64FirmwareRole role, const char* directory, const char* name,
                size_t size) {
    static C64Byte image[C64_KERNAL_SIZE + 1];
    static const uint8_t fingerprint[C64_SHA256_SIZE];
    C64Error error = { 0 };
    char path[1024];
    size_t length;
    FILE* file;

    (void)snprintf(path, sizeof path, "%s/c64/%s", directory, name);
    file = fopen(path, "rb");
    if (file == NULL) {
        (void)fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    length = fread(image, 1, size + 1, file);
    (void)fclose(file);
    if (c64_machine_load_firmware(machine, role, image, length, fingerprint, &error) !=
        C64_RESULT_OK) {
        (void)fprintf(stderr, "%s: %s\n", path, error.message);
        return 0;
    }
    return 1;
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
        !load(machine, C64_FIRMWARE_BASIC, directory, "basic.rom", C64_BASIC_SIZE) ||
        !load(machine, C64_FIRMWARE_KERNAL, directory, "kernal.rom", C64_KERNAL_SIZE) ||
        !load(machine, C64_FIRMWARE_CHARGEN, directory, "chargen.rom", C64_CHARGEN_SIZE) ||
        c64_machine_power_on(machine, &error) != C64_RESULT_OK ||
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
