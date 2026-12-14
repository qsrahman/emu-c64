/* Loading a PRG into a running machine and saving a frame, for the external runners. */
#ifndef C64_TEST_PRG_H
#define C64_TEST_PRG_H

#include <stdio.h>

#include "machine/machine.h"

#define KEY_BUFFER 0x0277u
#define KEY_COUNT 0x00C6u
/* BASIC's end-of-program pointer. */
#define VARTAB 0x002Du

/* Copies a PRG (load address, then bytes) into memory and types RUN. */
static inline int run_prg(C64Machine* machine, const char* path) {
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

static inline void put32(FILE* file, uint32_t value) {
    const uint8_t bytes[4] = { (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                               (uint8_t)(value >> 24) };
    (void)fwrite(bytes, 1, sizeof bytes, file);
}

/* A 32-bit top-down BMP, whose pixel order is the frame's BGRA. */
static inline int write_bmp(const char* path, const C64VideoFrame* frame) {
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

#endif
