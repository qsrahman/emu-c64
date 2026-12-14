#include "video/raster.h"

#include <string.h>

#define REG_CONTROL1 0x11u
#define REG_RASTER 0x12u
#define REG_IRQ_STATUS 0x19u
#define REG_FIRST_UNUSED 0x2Fu

void c64_raster_init(C64Raster* raster, unsigned cycles_per_line, unsigned lines_per_frame) {
    raster->cycles_per_line = cycles_per_line;
    raster->lines_per_frame = lines_per_frame;
    c64_raster_reset(raster);
}

void c64_raster_reset(C64Raster* raster) {
    raster->cycle = 0;
    raster->line = 0;
    raster->latched = 0;
    memset(raster->registers, 0, sizeof raster->registers);
}

static unsigned compare_line(const C64Raster* raster) {
    return raster->registers[REG_RASTER] | ((raster->registers[REG_CONTROL1] & 0x80u) << 1);
}

void c64_raster_tick(C64Raster* raster) {
    if (++raster->cycle < raster->cycles_per_line) {
        return;
    }
    raster->cycle = 0;
    if (++raster->line == raster->lines_per_frame) {
        raster->line = 0;
    }
    if (raster->line == compare_line(raster)) {
        raster->latched = 1;
    }
}

C64Byte c64_raster_read(const C64Raster* raster, unsigned reg) {
    reg &= 0x3Fu;
    if (reg >= REG_FIRST_UNUSED) {
        return 0xFF;
    }
    switch (reg) {
        case REG_CONTROL1:
            return (C64Byte)((raster->registers[reg] & 0x7Fu) | ((raster->line >> 1) & 0x80u));
        case REG_RASTER:
            return (C64Byte)(raster->line & 0xFFu);
        case REG_IRQ_STATUS:
            return (C64Byte)(0x70u | raster->latched);
        default:
            return raster->registers[reg];
    }
}

void c64_raster_write(C64Raster* raster, unsigned reg, C64Byte value) {
    reg &= 0x3Fu;
    if (reg == REG_IRQ_STATUS) {
        if (value & 0x01u) {
            raster->latched = 0;
        }
    } else if (reg < REG_FIRST_UNUSED) {
        raster->registers[reg] = value;
    }
}
