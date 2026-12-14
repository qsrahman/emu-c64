/* The headless frame runner: boots the user's firmware, optionally loads and RUNs a BASIC or
 * machine-code PRG, and captures what is on screen.
 *
 * usage: c64_frame ROM_DIRECTORY [--prg FILE] [--cycles N] [--ntsc] [--bmp FILE]
 *                  [--expect HASH]
 *
 * It prints a hash of the bordered picture; with --expect it fails when the hash differs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine/machine.h"
#include "roms.h"

#define BOOT_CYCLES 3000000u
#define KEY_BUFFER 0x0277u
#define KEY_COUNT 0x00C6u
/* BASIC's end-of-program pointer. */
#define VARTAB 0x002Du

/* Copies a PRG (load address, then bytes) into memory and types RUN. */
static int run_prg(C64Machine* machine, const char* path) {
    static uint8_t data[65536 + 2];
    static const char command[] = "RUN\r";
    FILE* file = fopen(path, "rb");
    size_t length;
    unsigned address;

    if (file == NULL) {
        (void)fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    length = fread(data, 1, sizeof data, file);
    (void)fclose(file);
    if (length < 3) {
        (void)fprintf(stderr, "%s is not a PRG\n", path);
        return 0;
    }
    address = data[0] | ((unsigned)data[1] << 8);
    if (length - 2 > 0x10000u - address) {
        (void)fprintf(stderr, "%s passes the end of memory\n", path);
        return 0;
    }
    for (size_t i = 2; i < length; i++) {
        c64_machine_poke(machine, (C64Word)(address + i - 2), data[i]);
    }
    address += (unsigned)length - 2;
    c64_machine_poke(machine, VARTAB, (C64Byte)address);
    c64_machine_poke(machine, VARTAB + 1, (C64Byte)(address >> 8));
    for (unsigned i = 0; i < sizeof command - 1; i++) {
        c64_machine_poke(machine, (C64Word)(KEY_BUFFER + i), (C64Byte)command[i]);
    }
    c64_machine_poke(machine, KEY_COUNT, (C64Byte)(sizeof command - 1));
    return 1;
}

/* FNV-1a over the bordered picture. */
static unsigned long long hash_of(const C64VideoFrame* frame) {
    unsigned long long hash = 0xCBF29CE484222325ull;

    for (uint32_t row = 0; row < frame->bordered.height; row++) {
        const uint8_t* line = frame->pixels + (size_t)(frame->bordered.y + row) * frame->stride +
                              4 * (size_t)frame->bordered.x;
        for (uint32_t i = 0; i < 4 * frame->bordered.width; i++) {
            hash = (hash ^ line[i]) * 0x100000001B3ull;
        }
    }
    return hash;
}

static void put32(FILE* file, uint32_t value) {
    const uint8_t bytes[4] = { (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                               (uint8_t)(value >> 24) };
    (void)fwrite(bytes, 1, sizeof bytes, file);
}

/* A 32-bit top-down BMP, whose pixel order is the frame's BGRA. */
static int write_bmp(const char* path, const C64VideoFrame* frame) {
    const uint32_t width = frame->bordered.width;
    const uint32_t height = frame->bordered.height;
    FILE* file = fopen(path, "wb");

    if (file == NULL) {
        return 0;
    }
    (void)fputs("BM", file);
    put32(file, 54 + 4 * width * height);
    put32(file, 0);
    put32(file, 54);
    put32(file, 40);
    put32(file, width);
    put32(file, (uint32_t)-(int32_t)height);
    put32(file, 1u | (32u << 16));
    for (int i = 0; i < 6; i++) {
        put32(file, 0);
    }
    for (uint32_t row = 0; row < height; row++) {
        (void)fwrite(frame->pixels + (size_t)(frame->bordered.y + row) * frame->stride +
                         4 * (size_t)frame->bordered.x,
                     4, width, file);
    }
    return fclose(file) == 0;
}

int main(int argc, char** argv) {
    C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };
    const char* prg = NULL;
    const char* bmp = NULL;
    const char* expected = NULL;
    unsigned long cycles = 3000000ul;
    C64Machine* machine = NULL;
    C64FrameExchange* frames = NULL;
    C64VideoFrame frame;
    C64Error error = { 0 };
    int status = EXIT_FAILURE;

    for (int i = 2; i < argc; i++) {
        const char* value = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "--ntsc") == 0) {
            model.video_standard = C64_VIDEO_NTSC;
        } else if (value != NULL && strcmp(argv[i], "--prg") == 0) {
            prg = argv[++i];
        } else if (value != NULL && strcmp(argv[i], "--bmp") == 0) {
            bmp = argv[++i];
        } else if (value != NULL && strcmp(argv[i], "--expect") == 0) {
            expected = argv[++i];
        } else if (value != NULL && strcmp(argv[i], "--cycles") == 0) {
            cycles = strtoul(argv[++i], NULL, 0);
        } else {
            (void)fprintf(stderr, "unknown option %s\n", argv[i]);
            return EXIT_FAILURE;
        }
    }
    if (argc < 2) {
        (void)fprintf(stderr, "usage: c64_frame ROM_DIRECTORY [options]\n");
        return EXIT_FAILURE;
    }

    if (c64_machine_create(&model, &machine, &error) == C64_RESULT_OK &&
        c64_frames_create(&frames, &error) == C64_RESULT_OK && load_roms(machine, argv[1]) &&
        c64_machine_power_on(machine, &error) == C64_RESULT_OK) {
        c64_machine_set_frame_exchange(machine, frames);
        (void)c64_machine_run_cycles(machine, BOOT_CYCLES, &error);
        if (prg == NULL || run_prg(machine, prg)) {
            (void)c64_machine_run_cycles(machine, cycles, &error);
            if (c64_frames_acquire(frames, &frame)) {
                char hash[24];
                (void)snprintf(hash, sizeof hash, "%016llx", hash_of(&frame));
                (void)printf("frame %ux%u hash %s\n", frame.bordered.width, frame.bordered.height,
                             hash);
                status = (bmp == NULL || write_bmp(bmp, &frame)) &&
                                 (expected == NULL || strcmp(expected, hash) == 0)
                             ? EXIT_SUCCESS
                             : EXIT_FAILURE;
                c64_frames_release(frames);
            }
        }
    } else if (error.message[0] != '\0') {
        (void)fprintf(stderr, "%s\n", error.message);
    }
    c64_machine_destroy(machine);
    c64_frames_destroy(frames);
    return status;
}
