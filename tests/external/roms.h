/* Loading the user's own firmware into a machine, for the external runners. */
#ifndef C64_TEST_ROMS_H
#define C64_TEST_ROMS_H

#include <stdio.h>

#include "C64Core.h"

static int load_rom(C64Machine* machine, C64FirmwareRole role, const char* directory,
                    const char* folder, const char* name, size_t size) {
    static uint8_t image[C64_DRIVE1541_ROM_SIZE + 1];
    static const uint8_t fingerprint[C64_SHA256_SIZE];
    C64Error error = { 0 };
    char path[1024];
    size_t length;
    FILE* file;

    (void)snprintf(path, sizeof path, "%s/%s/%s", directory, folder, name);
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

static int load_roms(C64Machine* machine, const char* directory) {
    return load_rom(machine, C64_FIRMWARE_BASIC, directory, "c64", "basic.rom", C64_BASIC_SIZE) &&
           load_rom(machine, C64_FIRMWARE_KERNAL, directory, "c64", "kernal.rom",
                    C64_KERNAL_SIZE) &&
           load_rom(machine, C64_FIRMWARE_CHARGEN, directory, "c64", "chargen.rom",
                    C64_CHARGEN_SIZE);
}

/* The 1541 ROM, and a drive that uses it. Call before power on. */
static inline int load_drive(C64Machine* machine, const char* directory) {
    C64Error error = { 0 };

    return load_rom(machine, C64_FIRMWARE_DRIVE1541, directory, "drive1541", "1541.rom",
                    C64_DRIVE1541_ROM_SIZE) &&
           c64_machine_set_drive_attached(machine, true, &error) == C64_RESULT_OK;
}

#endif
