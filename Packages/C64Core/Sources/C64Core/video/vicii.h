#ifndef C64_VIDEO_VICII_H
#define C64_VIDEO_VICII_H

#include <stdbool.h>
#include <stdint.h>

#include "c64_types.h"

/* The VIC-II, run one CPU cycle at a time from a table of what the chip does in each cycle of a
 * raster line. It draws eight pixels per cycle. Behavior follows Christian Bauer, "The MOS
 * 6567/6569 video controller (VIC-II) and its application in the Commodore 64". Not proven
 * cycle-exact: see docs/timing.md. */

#define C64_VIC_MAX_CYCLES 65
#define C64_VIC_FRAME_WIDTH 416

/* What the chip reads. address is 14 bits: the machine applies the bank and the PLA. */
typedef struct C64VicMemory {
    C64Byte (*read)(void* context, C64Word address);
    C64Byte (*color)(void* context, C64Word index); /* color RAM, low four bits */
    void* context;
} C64VicMemory;

/* One cycle of a raster line. */
typedef struct C64VicCycle {
    uint16_t x;         /* X coordinate of the first of the cycle's eight pixels */
    uint16_t actions;   /* C64_VIC_* flags */
    int8_t sprite_ptr;  /* sprite whose pointer and first byte are read here, or -1 */
    int8_t sprite_tail; /* sprite whose second and third bytes are read here, or -1 */
    uint8_t sprite_ba;  /* sprites for which BA is low */
} C64VicCycle;

typedef struct C64VicSprite {
    bool dma;
    bool display;
    bool expand_ff;
    C64Byte mc;
    C64Byte mc_base;
    C64Byte pointer;
    uint32_t data; /* the three bytes of the current row */
    bool armed;    /* data is waiting for the beam to reach X */
    uint32_t shift;
    unsigned dots_left; /* bits still to be shifted out */
    unsigned phase;     /* counts pixels for X expansion and multicolor */
    unsigned pair;
} C64VicSprite;

typedef struct C64VicII {
    C64VicMemory memory;
    /* Model */
    unsigned cycles_per_line;
    unsigned lines;
    unsigned first_line; /* raster line of the top framebuffer row */
    unsigned height;     /* framebuffer rows */
    C64VicCycle table[C64_VIC_MAX_CYCLES];

    /* Position */
    unsigned cycle; /* 1 to cycles_per_line */
    unsigned line;

    C64Byte registers[0x40];
    unsigned compare_line;
    C64Byte irq_latch;
    C64Byte sprite_collisions;
    C64Byte background_collisions;

    /* Video matrix logic */
    bool den_seen; /* DEN was set during line $30, so bad lines can happen */
    bool bad_line;
    bool display_state;
    unsigned vc;
    unsigned vc_base;
    unsigned vmli;
    unsigned rc;
    uint16_t matrix[40]; /* character code and color of the current text row */
    /* The graphics byte fetched this cycle is drawn in the next one. */
    C64Byte g_data;
    uint16_t g_matrix;
    C64Byte g_next_data;
    uint16_t g_next_matrix;
    C64Byte shift;
    uint16_t shift_matrix;
    unsigned shift_phase;
    unsigned shift_pair;

    bool main_border;
    bool vertical_border;

    C64VicSprite sprites[8];

    C64Byte data_bus; /* the last first-half fetch: what an undriven read returns */
    bool ba;          /* true while the chip holds BA low */

    /* Output. NULL draws nothing; collisions are still found. */
    uint8_t* pixels; /* BGRA, C64_VIC_FRAME_WIDTH x height */
    uint32_t palette[16];
    bool frame_done; /* set when the last framebuffer row has been drawn */
} C64VicII;

/* memory is copied; its context must outlive the chip. */
void c64_vicii_init(C64VicII* vic, bool ntsc, const C64VicMemory* memory);
void c64_vicii_reset(C64VicII* vic);
void c64_vicii_tick(C64VicII* vic); /* one CPU cycle */

bool c64_vicii_irq(const C64VicII* vic);

/* reg is mirrored every 64 bytes. peek has no side effects; read clears the collision registers
 * as the chip does. */
C64Byte c64_vicii_peek(const C64VicII* vic, unsigned reg);
C64Byte c64_vicii_read(C64VicII* vic, unsigned reg);
void c64_vicii_write(C64VicII* vic, unsigned reg, C64Byte value);

#endif
