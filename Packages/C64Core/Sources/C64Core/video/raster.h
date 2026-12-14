#ifndef C64_VIDEO_RASTER_H
#define C64_VIDEO_RASTER_H

#include <stdint.h>

#include "c64_types.h"

/* A placeholder for the VIC-II until Phase 3: its registers as plain storage, plus the raster
 * counter and raster-compare latch that the KERNAL needs in order to boot. No video, no
 * interrupts, no DMA. */
typedef struct C64Raster {
    unsigned cycles_per_line;
    unsigned lines_per_frame;
    unsigned cycle;
    unsigned line;
    C64Byte registers[0x40];
    C64Byte latched; /* $D019 bit 0 */
} C64Raster;

void c64_raster_init(C64Raster* raster, unsigned cycles_per_line, unsigned lines_per_frame);
void c64_raster_reset(C64Raster* raster);
void c64_raster_tick(C64Raster* raster); /* one CPU cycle */

/* reg is mirrored every 64 bytes. */
C64Byte c64_raster_read(const C64Raster* raster, unsigned reg);
void c64_raster_write(C64Raster* raster, unsigned reg, C64Byte value);

#endif
