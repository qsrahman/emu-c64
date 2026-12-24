#ifndef C64_VIDEO_VICII_H
#define C64_VIDEO_VICII_H

#include <stdbool.h>
#include <stdint.h>

#include "c64_types.h"
#include "core/state_io.h"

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
    C64Byte (*cpu_bus)(void* context); /* what the stalled or writing CPU has on the data bus */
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
    bool was_displayed; /* display before cycle 58 changed it, for that cycle's first pixels */
    bool expand_ff;
    C64Byte mc;
    C64Byte mc_base;
    C64Byte pointer;
    uint32_t data; /* the three bytes of the current row */
    bool active;   /* started at its X and not yet run out */
    uint32_t shift;
    unsigned phase; /* bit 0: an expanded dot's second pixel; bit 1: a pair's second bit */
    unsigned pair;  /* the dot's value: 0 to 3, hires dots using 0 and 2 */
} C64VicSprite;

#define C64_VIC_TAIL 4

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
    bool raster_match; /* the line matched when last looked at; only a new match interrupts */
    C64Byte irq_latch;
    C64Byte sprite_collisions;
    C64Byte background_collisions;
    /* Collisions in the pixels drawn so far, which the registers and their interrupts take over
     * only at the next cycle: the CPU sees neither in the cycle they are drawn. */
    C64Byte sprite_collisions_drawn;
    C64Byte background_collisions_drawn;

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
    C64Byte control1_before; /* $D011 as the last cycle's fetches saw it */
    uint16_t g_next_matrix;
    C64Byte shift;
    uint16_t shift_matrix;
    unsigned shift_phase;
    unsigned shift_pair;

    bool main_border;
    bool vertical_border;
    bool vertical_set; /* the bottom line has been matched: the border closes at the next compare */

    /* A pixel's color is decided by a register one cycle before the register is looked up, so a
     * color written by the CPU shows from the second pixel of the cycle it is written in. */
    uint8_t pending[8];   /* color register of each pixel of the last cycle, or a fixed color */
    uint8_t* pending_out; /* where those pixels go; NULL if they are not visible */
    unsigned pending_row; /* the framebuffer row pending_out is in, while it is not NULL */
    int pending_column;
    C64Byte pending_old[0x40]; /* the registers as they were, for the first pixel */
    /* The last four pixels of a cycle get their sprites only after the CPU has had its turn, since a
     * write in the cycle to priority, expansion or multicolor reaches them. */
    bool tail;                        /* they are waiting */
    uint8_t tail_color[C64_VIC_TAIL]; /* the graphics pixels' color sources */
    uint8_t tail_foreground;          /* bit n: pixel n is foreground */
    uint8_t tail_border;              /* bit n: pixel n is under the border */
    /* A write to the mode bits reaches them too, so the shifter as it was before them is kept
     * until then. Not saved: a state is taken after the CPU's turn. */
    C64Byte late_shift;
    uint16_t late_matrix;
    unsigned late_phase;
    unsigned late_pair;
    unsigned late_scroll; /* the pixel at which late_data and late_cell enter the shifter */
    C64Byte late_data;
    uint16_t late_cell;

    C64VicSprite sprites[8];
    /* The sprite registers as the sprite sequencers see them, which is later than written. */
    C64Byte sprite_x[8];
    C64Byte sprite_x_msb;
    C64Byte sprite_priority;
    C64Byte sprite_multicolor;
    C64Byte sprite_expand_x;

    bool lp_line;      /* the level of the light pen input, which idles high */
    bool lp_triggered; /* it has latched a position in this frame */

    C64Byte refresh;  /* the DRAM refresh counter */
    C64Byte data_bus; /* the last first-half fetch: what an undriven read returns */
    bool ba;          /* true while the chip holds BA low */
    unsigned ba_age;  /* cycles BA has been low for, before this one */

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
/* The framebuffer column of the first of a cycle's eight pixels; may be outside the frame. */
int c64_vicii_column(unsigned cycle);

/* reg is mirrored every 64 bytes. peek has no side effects; read clears the collision registers
 * as the chip does. */
C64Byte c64_vicii_peek(const C64VicII* vic, unsigned reg);
C64Byte c64_vicii_read(C64VicII* vic, unsigned reg);
void c64_vicii_write(C64VicII* vic, unsigned reg, C64Byte value);
/* The light pen input (CIA 1 port B bit 4, shared with control port 1's fire button). A falling
 * edge latches the beam position into $D013/$D014, once per frame. */
void c64_vicii_set_light_pen(C64VicII* vic, bool level);

/* The version the VIC-II writes; the load takes this or an older one. */
#define C64_VICII_STATE_VERSION 6

/* Save states. The model (PAL or NTSC, the cycle table), the memory callbacks, the palette and the
 * framebuffer are not state. The load fills *vic, which must be a copy of the live chip: it
 * re-aims the pending pixels at vic->pixels, so set that first. It returns false if the bytes are
 * not a state the chip can be in. */
void c64_vicii_save_state(const C64VicII* vic, C64StateWriter* writer);
bool c64_vicii_load_state(C64VicII* vic, C64StateReader* reader, uint16_t version);

#endif
