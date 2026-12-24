#include "video/vicii.h"

#include <string.h>

/* What happens in a cycle, besides sprite fetches. */
enum {
    C64_VIC_BA_LINE = 1 << 0,   /* BA is low here on a bad line */
    C64_VIC_C_ACCESS = 1 << 1,  /* read the video matrix on a bad line */
    C64_VIC_G_ACCESS = 1 << 2,  /* read graphics */
    C64_VIC_LOAD_VC = 1 << 3,   /* start of the text columns */
    C64_VIC_MC_BASE = 1 << 4,   /* advance the sprites' data counters */
    C64_VIC_DMA_CHECK = 1 << 5, /* does a sprite start on this line? */
    C64_VIC_EXPAND = 1 << 6,    /* toggle the Y expansion flip-flops */
    C64_VIC_SPRITE_ON = 1 << 7, /* turn sprite display on or off */
    C64_VIC_UPDATE_RC = 1 << 8, /* end of the character row */
    C64_VIC_REFRESH = 1 << 9,   /* one of the line's five DRAM refresh reads */
};

enum {
    REG_SPRITE_X_MSB = 0x10,
    REG_CONTROL1 = 0x11,
    REG_RASTER = 0x12,
    REG_SPRITE_ENABLE = 0x15,
    REG_CONTROL2 = 0x16,
    REG_EXPAND_Y = 0x17,
    REG_POINTERS = 0x18,
    REG_IRQ_STATUS = 0x19,
    REG_LIGHT_PEN_X = 0x13,
    REG_LIGHT_PEN_Y = 0x14,
    REG_IRQ_ENABLE = 0x1A,
    REG_PRIORITY = 0x1B,
    REG_MULTICOLOR = 0x1C,
    REG_EXPAND_X = 0x1D,
    REG_SPRITE_COLLISION = 0x1E,
    REG_BACKGROUND_COLLISION = 0x1F,
    REG_BORDER_COLOR = 0x20,
    REG_BACKGROUND0 = 0x21,
    REG_SPRITE_MC0 = 0x25,
    REG_SPRITE_MC1 = 0x26,
    REG_SPRITE_COLOR0 = 0x27,
    REG_FIRST_UNUSED = 0x2F
};

/* The CPU may still write for this many cycles after BA falls, and keeps the bus until then. */
#define BA_LEAD_CYCLES 3u

/* The cycle whose write to $D017 reaches the sprite counters as they are being updated. */
#define CRUNCH_CYCLE 15u

enum { IRQ_RASTER = 0x01, IRQ_BACKGROUND = 0x02, IRQ_SPRITE = 0x04, IRQ_LIGHT_PEN = 0x08 };

/* Framebuffer column 0 is this many pixels into a raster line: 24 pixels before cycle 14. */
#define FIRST_COLUMN_PIXEL 80
#define FIRST_BAD_LINE 0x30u
#define LAST_BAD_LINE 0xF7u

/* ---- the cycle table ---- */

static void build_table(C64VicII* vic, bool ntsc) {
    const unsigned cycles = vic->cycles_per_line;
    /* The 6567R8 has two more cycles, placed before the sprite fetches. */
    const unsigned extra = ntsc ? 1u : 0u;
    const unsigned first_sprite = 58 + extra;

    memset(vic->table, 0, sizeof vic->table);
    for (unsigned c = 1; c <= cycles; c++) {
        C64VicCycle* cycle = &vic->table[c - 1];

        cycle->sprite_ptr = -1;
        cycle->sprite_tail = -1;
        /* X is 0 at cycle 14. Before it the values continue from the end of the line. */
        cycle->x = (uint16_t)(c >= 14 ? 8 * (c - 14) : (ntsc ? 512u : 504u) - 8 * (14 - c));
        if (c >= 11 && c <= 15) {
            cycle->actions |= C64_VIC_REFRESH;
        }
        if (c >= 12 && c <= 54) {
            cycle->actions |= C64_VIC_BA_LINE;
        }
        if (c >= 15 && c <= 54) {
            cycle->actions |= C64_VIC_C_ACCESS;
        }
        if (c >= 16 && c <= 55) {
            cycle->actions |= C64_VIC_G_ACCESS;
        }
    }
    vic->table[14 - 1].actions |= C64_VIC_LOAD_VC;
    vic->table[16 - 1].actions |= C64_VIC_MC_BASE;
    vic->table[55 + extra - 1].actions |= C64_VIC_DMA_CHECK;
    /* The toggle follows the DMA checks, so that a $D017 write in cycle 55 still counts. */
    vic->table[56 + extra - 1].actions |= C64_VIC_DMA_CHECK | C64_VIC_EXPAND;
    vic->table[58 - 1].actions |= C64_VIC_UPDATE_RC;
    vic->table[first_sprite - 1].actions |= C64_VIC_SPRITE_ON;

    /* Each sprite takes two cycles, and BA goes low three cycles ahead of them. */
    for (unsigned n = 0; n < 8; n++) {
        const unsigned at = (first_sprite - 1 + 2 * n) % cycles; /* 0-based */

        vic->table[at].sprite_ptr = (int8_t)n;
        vic->table[(at + 1) % cycles].sprite_tail = (int8_t)n;
        for (unsigned offset = 0; offset < 5; offset++) {
            vic->table[(at + cycles - 3 + offset) % cycles].sprite_ba |= (uint8_t)(1u << n);
        }
    }
}

void c64_vicii_init(C64VicII* vic, bool ntsc, const C64VicMemory* memory) {
    memset(vic, 0, sizeof *vic);
    vic->memory = *memory;
    vic->cycles_per_line = ntsc ? 65 : 63;
    vic->lines = ntsc ? 263 : 312;
    /* The text window is lines 51 to 250. NTSC's bottom border wraps past line 0. */
    vic->first_line = ntsc ? 27 : 8;
    vic->height = ntsc ? 248 : 286;
    build_table(vic, ntsc);
    c64_vicii_reset(vic);
}

void c64_vicii_reset(C64VicII* vic) {
    vic->cycle = 0;
    vic->line = 0;
    vic->refresh = 0xFF;
    memset(vic->registers, 0, sizeof vic->registers);
    memset(vic->matrix, 0, sizeof vic->matrix);
    memset(vic->sprites, 0, sizeof vic->sprites);
    for (unsigned n = 0; n < 8; n++) {
        vic->sprites[n].expand_ff = true;
    }
    vic->compare_line = 0;
    vic->raster_match = true; /* the reset position is the compare line */
    vic->irq_latch = 0;
    vic->sprite_collisions = 0;
    vic->background_collisions = 0;
    vic->sprite_collisions_drawn = vic->background_collisions_drawn = 0;
    vic->den_seen = false;
    vic->bad_line = false;
    vic->display_state = false;
    vic->vc = vic->vc_base = vic->vmli = vic->rc = 0;
    vic->g_data = vic->g_next_data = vic->shift = 0;
    vic->g_matrix = vic->g_next_matrix = vic->shift_matrix = 0;
    vic->shift_phase = vic->shift_pair = 0;
    vic->main_border = true;
    vic->vertical_border = true;
    vic->data_bus = 0;
    vic->ba = false;
    vic->ba_age = 0;
    vic->frame_done = false;
    vic->pending_out = NULL;
    vic->tail = false;
    memset(vic->sprite_x, 0, sizeof vic->sprite_x);
    vic->sprite_x_msb = vic->sprite_priority = 0;
    vic->sprite_multicolor = vic->sprite_expand_x = 0;
    vic->lp_line = true;
    vic->lp_triggered = false;
}

/* The offset and the frame start values are those of the 6569 and 6567 dumps in the VICE
 * "lightpen" program. */
static void latch_light_pen(C64VicII* vic, unsigned x, unsigned line) {
    vic->lp_triggered = true;
    vic->registers[REG_LIGHT_PEN_X] = (C64Byte)(x >> 1);
    vic->registers[REG_LIGHT_PEN_Y] = (C64Byte)line;
    vic->irq_latch |= IRQ_LIGHT_PEN;
}

void c64_vicii_set_light_pen(C64VicII* vic, bool level) {
    const bool fell = vic->lp_line && !level;

    vic->lp_line = level;
    /* The position is taken in the cycle after the edge, and the last line takes none. */
    if (!fell || vic->lp_triggered || vic->cycle == 0 || vic->line == vic->lines - 1u ||
        (vic->line == 0 && vic->cycle == 1)) { /* the frame start takes this one */
        return;
    }
    const bool wraps = vic->cycle == vic->cycles_per_line;
    latch_light_pen(vic, vic->table[wraps ? 0 : vic->cycle].x + 4u, vic->line + (wraps ? 1u : 0u));
}

bool c64_vicii_irq(const C64VicII* vic) {
    return (vic->irq_latch & vic->registers[REG_IRQ_ENABLE] & 0x0Fu) != 0;
}

/* ---- registers ---- */

/* The raster counter goes back to 0 one cycle into the first line. */
static unsigned raster_counter(const C64VicII* vic) {
    return vic->line == 0 && vic->cycle == 1 ? vic->lines - 1u : vic->line;
}

C64Byte c64_vicii_peek(const C64VicII* vic, unsigned reg) {
    reg &= 0x3Fu;
    if (reg >= REG_FIRST_UNUSED) {
        return 0xFF;
    }
    if (reg >= REG_BORDER_COLOR) {
        return (C64Byte)(vic->registers[reg] | 0xF0u);
    }
    switch (reg) {
        case REG_CONTROL1:
            return (C64Byte)((vic->registers[reg] & 0x7Fu) | ((raster_counter(vic) >> 1) & 0x80u));
        case REG_RASTER:
            return (C64Byte)(raster_counter(vic) & 0xFFu);
        case REG_CONTROL2:
            return (C64Byte)(vic->registers[reg] | 0xC0u);
        case REG_POINTERS:
            return (C64Byte)(vic->registers[reg] | 0x01u);
        case REG_IRQ_STATUS:
            return (C64Byte)(vic->irq_latch | 0x70u | (c64_vicii_irq(vic) ? 0x80u : 0u));
        case REG_IRQ_ENABLE:
            return (C64Byte)(vic->registers[reg] | 0xF0u);
        case REG_SPRITE_COLLISION:
            return vic->sprite_collisions;
        case REG_BACKGROUND_COLLISION:
            return vic->background_collisions;
        default:
            return vic->registers[reg];
    }
}

C64Byte c64_vicii_read(C64VicII* vic, unsigned reg) {
    const C64Byte value = c64_vicii_peek(vic, reg);

    reg &= 0x3Fu;
    if (reg == REG_SPRITE_COLLISION) {
        vic->sprite_collisions = 0;
    } else if (reg == REG_BACKGROUND_COLLISION) {
        vic->background_collisions = 0;
    }
    return value;
}

/* A color source: a color register's number, or FIXED plus one of the sixteen colors. */
#define FIXED 0x40u

typedef struct Dot {
    unsigned color;  /* a color source */
    bool foreground; /* for sprite priority and collisions */
} Dot;

/* The mode bits as one graphics pixel sees them. */
typedef struct Mode {
    bool extended;   /* ECM */
    bool bitmap;     /* BMM */
    bool multicolor; /* MCM, as the color lookup has it */
    bool pairs;      /* MCM, as the shifter has it */
} Mode;

static Mode mode_of(C64Byte control1, C64Byte control2) {
    const Mode mode = { (control1 & 0x40u) != 0, (control1 & 0x20u) != 0, (control2 & 0x10u) != 0,
                        (control2 & 0x10u) != 0 };
    return mode;
}

/* The next pixel from the shifter. In multicolor text, cells with a color below 8 stay single
 * color. */
static Dot graphics_dot(C64VicII* vic, Mode mode) {
    const unsigned cell = vic->shift_matrix;
    const unsigned low = cell & 0x0Fu;
    const unsigned high = (cell >> 4) & 0x0Fu;
    const unsigned color = (cell >> 8) & 0x0Fu;
    const bool wide = mode.bitmap || (color & 8u) != 0;
    const bool top = (vic->shift & 0x80u) != 0;
    Dot dot = { FIXED, false }; /* black */

    if (mode.pairs && wide) {
        if ((vic->shift_phase & 1u) == 0) {
            vic->shift_pair = vic->shift >> 6;
        }
    } else if (mode.pairs) {
        vic->shift_pair = top ? 3u : 0u;
    } else {
        /* A single bit reads as 2 where the cell could be multicolor, which shows while MCM and
         * the shifter disagree. */
        vic->shift_pair = !top ? 0u : wide ? 2u : 3u;
    }
    const unsigned value = vic->shift_pair;
    vic->shift = (C64Byte)(vic->shift << 1);
    vic->shift_phase++;

    dot.foreground = value >= 2;
    if (mode.extended && (mode.bitmap || mode.multicolor)) {
        return dot; /* invalid modes show black */
    }
    if (mode.bitmap) {
        if (!mode.multicolor) {
            dot.color = FIXED | (value >= 2 ? high : low);
        } else {
            dot.color = value == 0 ? REG_BACKGROUND0
                                   : FIXED | (value == 1   ? high
                                              : value == 2 ? low
                                                           : color);
        }
    } else if (mode.multicolor) {
        dot.color = value == 3 ? FIXED | (color & 7u) : REG_BACKGROUND0 + value;
    } else if (value >= 2) {
        dot.color = FIXED | color;
    } else {
        /* Extended color mode picks the background with the top two bits of the code. */
        dot.color = REG_BACKGROUND0 + (mode.extended ? (cell >> 6) & 3u : 0);
    }
    return dot;
}

/* The byte and cell fetched in the last cycle enter the shifter. */
static void load_shifter(C64VicII* vic, C64Byte data, uint16_t matrix) {
    vic->shift = data;
    vic->shift_matrix = matrix;
    vic->shift_phase = 0;
}

/* Called for a CPU write to a control register, with what the registers held before it: draws the
 * graphics pixels of this cycle that the write reaches again. ECM and BMM take both old and new
 * bits for two pixels from the fifth, then the new ones; MCM reaches the colors at the fifth pixel
 * and the shifter at the eighth. After the VICE project's VIC-II for the 6569. */
static void apply_late_mode(C64VicII* vic, C64Byte old1, C64Byte old2) {
    const C64Byte now1 = vic->registers[REG_CONTROL1];
    const C64Byte now2 = vic->registers[REG_CONTROL2];

    if (!vic->tail || (((old1 ^ now1) & 0x60u) | ((old2 ^ now2) & 0x10u)) == 0) {
        return;
    }
    vic->shift = vic->late_shift;
    vic->shift_matrix = vic->late_matrix;
    vic->shift_phase = vic->late_phase;
    vic->shift_pair = vic->late_pair;
    vic->tail_foreground = 0;
    for (unsigned n = 0; n < C64_VIC_TAIL; n++) {
        const unsigned p = 8 - C64_VIC_TAIL + n;
        Mode mode = mode_of(p < 6 ? (C64Byte)(old1 | now1) : now1, now2);

        if (p == 7) {
            if (mode.multicolor && (old2 & 0x10u) == 0) {
                vic->shift_phase |= 1u;
            }
        } else {
            mode.pairs = (old2 & 0x10u) != 0;
        }
        if (p == vic->late_scroll) {
            load_shifter(vic, vic->late_data, vic->late_cell);
        }
        if (vic->vertical_border) {
            vic->shift = 0;
            vic->shift_pair = 0;
        }
        const Dot dot = graphics_dot(vic, mode);
        vic->tail_color[n] = (uint8_t)dot.color;
        vic->tail_foreground |= (uint8_t)((unsigned)dot.foreground << n);
    }
}

/* The 38 column right edge is the last pixel of its cycle, late enough for the compare to see a
 * write made in that cycle. */
static void apply_late_right_edge(C64VicII* vic, C64Byte old2) {
    if (vic->tail && vic->cycle != 0 && (old2 & 0x08u) != 0 &&
        (vic->registers[REG_CONTROL2] & 0x08u) == 0 && vic->table[vic->cycle - 1].x + 7u == 335u) {
        vic->main_border = true;
        vic->tail_border |= (uint8_t)(1u << (C64_VIC_TAIL - 1u));
    }
}

void c64_vicii_write(C64VicII* vic, unsigned reg, C64Byte value) {
    reg &= 0x3Fu;
    if (reg >= REG_FIRST_UNUSED || reg == REG_LIGHT_PEN_X || reg == REG_LIGHT_PEN_Y ||
        reg == REG_SPRITE_COLLISION || reg == REG_BACKGROUND_COLLISION) {
        return;
    }
    if (reg == REG_IRQ_STATUS) {
        vic->irq_latch &= (C64Byte)~value;
        return;
    }
    const C64Byte old1 = vic->registers[REG_CONTROL1];
    const C64Byte old2 = vic->registers[REG_CONTROL2];
    vic->registers[reg] = value;
    if (reg == REG_CONTROL1 || reg == REG_CONTROL2) {
        apply_late_mode(vic, old1, old2);
        apply_late_right_edge(vic, old2);
    }
    if (reg == REG_CONTROL1 || reg == REG_RASTER) {
        const unsigned compare =
            vic->registers[REG_RASTER] | ((vic->registers[REG_CONTROL1] & 0x80u) << 1);
        /* Setting the compare value to the current line raises the interrupt at once. */
        if (compare != vic->compare_line && compare == vic->line) {
            vic->irq_latch |= IRQ_RASTER;
            vic->raster_match = true;
        }
        vic->compare_line = compare;
    } else if (reg == REG_EXPAND_Y) {
        for (unsigned n = 0; n < 8; n++) {
            C64VicSprite* sprite = &vic->sprites[n];
            if ((value & (1u << n)) != 0 || sprite->expand_ff) {
                continue;
            }
            sprite->expand_ff = true;
            /* "Sprite crunch": cleared just before the data counter's base is updated, the two
             * counters get mixed bit by bit. */
            if (vic->cycle == CRUNCH_CYCLE) {
                sprite->mc = (C64Byte)((0x2Au & (sprite->mc_base & sprite->mc)) |
                                       (0x15u & (sprite->mc_base | sprite->mc)));
            }
        }
    }
}

/* ---- memory fetches ---- */

static C64Byte fetch(C64VicII* vic, unsigned address) {
    return vic->memory.read(vic->memory.context, (C64Word)(address & 0x3FFFu));
}

static unsigned matrix_base(const C64VicII* vic) {
    return (vic->registers[REG_POINTERS] & 0xF0u) << 6;
}

/* display is the display state as it was before this cycle's bad line check: a bad line forced in
 * mid-line reaches the graphics fetch one cycle later. */
static void graphics_access(C64VicII* vic, bool display) {
    const C64Byte control1 = vic->registers[REG_CONTROL1];
    /* A bitmap fetch also follows the bit as it was a cycle earlier. */
    const bool bitmap = ((control1 | vic->control1_before) & 0x20u) != 0;
    const bool extended = (control1 & 0x40u) != 0;
    unsigned address = 0x3FFF;
    uint16_t cell = 0;

    if (display) {
        cell = vic->matrix[vic->vmli];
        if (bitmap) {
            address = ((vic->registers[REG_POINTERS] & 0x08u) << 10) | (vic->vc << 3) | vic->rc;
        } else {
            address =
                ((vic->registers[REG_POINTERS] & 0x0Eu) << 10) | ((cell & 0xFFu) << 3) | vic->rc;
        }
    }
    if (extended) {
        address &= 0x39FFu; /* address lines 9 and 10 are held low */
    }
    vic->data_bus = fetch(vic, address);
    vic->g_next_data = vic->data_bus;
    vic->g_next_matrix = cell;
    if (display) {
        vic->vc = (vic->vc + 1) & 0x3FFu;
        vic->vmli = (vic->vmli + 1) % 40;
    }
}

static void matrix_access(C64VicII* vic) {
    C64Byte code = 0xFF;
    C64Byte color;

    /* Until the CPU has given up the bus, the chip sees $FF, and color RAM's data lines carry
     * whatever the CPU is moving. */
    if (vic->ba_age >= BA_LEAD_CYCLES) {
        code = fetch(vic, matrix_base(vic) | vic->vc);
        color = vic->memory.color(vic->memory.context, (C64Word)vic->vc) & 0x0Fu;
    } else {
        color = vic->memory.cpu_bus(vic->memory.context) & 0x0Fu;
    }

    vic->matrix[vic->vmli] = (uint16_t)(code | (color << 8));
}

/* second_half: the access is in the CPU's half of the cycle, which the chip only has once BA has
 * been low long enough. Until then it reads $FF. */
static void load_sprite_byte(C64VicII* vic, C64VicSprite* sprite, bool second_half) {
    const C64Byte byte = second_half && vic->ba_age < BA_LEAD_CYCLES
                             ? 0xFF
                             : fetch(vic, ((unsigned)sprite->pointer << 6) | sprite->mc);

    sprite->data = ((sprite->data << 8) | byte) & 0xFFFFFFu;
    sprite->mc = (C64Byte)((sprite->mc + 1u) & 0x3Fu);
}

/* ---- per-cycle logic ---- */

static void advance_position(C64VicII* vic) {
    if (++vic->cycle <= vic->cycles_per_line) {
        return;
    }
    vic->cycle = 1;
    if (++vic->line == vic->lines) {
        vic->line = 0;
        vic->refresh = 0xFF;
        vic->vc_base = 0;
        vic->den_seen = false;
        vic->lp_triggered = false;
    }
}

static void check_raster_interrupt(C64VicII* vic) {
    /* Line 0 compares one cycle later than the others. */
    if (vic->line == 0 && vic->cycle == 1) {
        return;
    }
    const bool match = vic->line == vic->compare_line;
    if (match && !vic->raster_match) {
        vic->irq_latch |= IRQ_RASTER;
    }
    vic->raster_match = match;
}

static void check_bad_line(C64VicII* vic) {
    const C64Byte control1 = vic->registers[REG_CONTROL1];

    if (vic->line == FIRST_BAD_LINE && (control1 & 0x10u) != 0) {
        vic->den_seen = true;
    }
    vic->bad_line = vic->den_seen && vic->line >= FIRST_BAD_LINE && vic->line <= LAST_BAD_LINE &&
                    (vic->line & 7u) == (control1 & 7u);
    if (vic->bad_line) {
        vic->display_state = true;
    }
}

static void sprite_logic(C64VicII* vic, unsigned actions) {
    const C64Byte enable = vic->registers[REG_SPRITE_ENABLE];
    const C64Byte expand_y = vic->registers[REG_EXPAND_Y];

    for (unsigned n = 0; n < 8; n++) {
        C64VicSprite* sprite = &vic->sprites[n];
        const unsigned bit = 1u << n;
        const bool on_line = vic->registers[2 * n + 1] == (vic->line & 0xFFu);

        if ((actions & C64_VIC_MC_BASE) && sprite->expand_ff && sprite->dma) {
            sprite->mc_base = sprite->mc;
            if (sprite->mc_base == 63) {
                sprite->dma = false; /* the last row is still to be drawn */
            }
        }
        if ((actions & C64_VIC_DMA_CHECK) && (enable & bit) && on_line && !sprite->dma) {
            sprite->dma = true;
            sprite->mc_base = 0;
            sprite->expand_ff = true;
        }
        if ((actions & C64_VIC_EXPAND) && (expand_y & bit)) {
            sprite->expand_ff = !sprite->expand_ff;
        }
        if (actions & C64_VIC_SPRITE_ON) {
            sprite->mc = sprite->mc_base;
            sprite->was_displayed = sprite->display;
            if (!sprite->dma) {
                sprite->display = false;
            } else if (on_line && (enable & bit)) {
                sprite->display = true;
            }
        }
    }
}

static void video_matrix_logic(C64VicII* vic, unsigned actions) {
    if (actions & C64_VIC_LOAD_VC) {
        vic->vc = vic->vc_base;
        vic->vmli = 0;
        if (vic->bad_line) {
            vic->rc = 0;
        }
    }
    if (actions & C64_VIC_UPDATE_RC) {
        if (vic->rc == 7) {
            vic->vc_base = vic->vc;
            if (!vic->bad_line) {
                vic->display_state = false;
            }
        }
        if (vic->display_state) {
            vic->rc = (vic->rc + 1) & 7u;
        }
    }
}

/* ---- drawing ---- */

/* The sprite's color source here: -1 if transparent.
 *
 * A sprite whose display is on starts when the beam matches its X, unless it is already running,
 * and runs until its shift register and last dot are empty. While its own data is fetched it is
 * held: from the fourth pixel of the first cycle to the seventh of the second it shows the dot it
 * had and cannot start. It is stopped at the third pixel of the second cycle and reloaded at the
 * fifth. These rules follow the behaviour of the VICE project's VIC-II; the single bit taken
 * just before the hold is fitted to its "spritefetchbug" reference image. */
static int sprite_dot(C64VicII* vic, unsigned n, unsigned x) {
    C64VicSprite* sprite = &vic->sprites[n];
    const unsigned bit = 1u << n;
    const unsigned position = vic->sprite_x[n] | ((vic->sprite_x_msb & bit) ? 0x100u : 0u);
    const bool multicolor = (vic->sprite_multicolor & bit) != 0;
    const bool expanded = (vic->sprite_expand_x & bit) != 0;
    const C64VicCycle* cycle = &vic->table[vic->cycle - 1];
    const unsigned pixel = x - cycle->x;
    const bool first = cycle->sprite_ptr == (int)n;
    const bool second = cycle->sprite_tail == (int)n;
    const bool held = (first && pixel >= 3) || (second && pixel < 7);
    int color = -1;

    if (second && pixel == 2) {
        sprite->active = false;
    }
    if (second && pixel == 4) {
        sprite->shift = sprite->data;
    }
    /* The change of display made in cycle 58 reaches the comparison from its fifth pixel. */
    const bool displayed = (cycle->actions & C64_VIC_SPRITE_ON) != 0 && pixel < 4
                               ? sprite->was_displayed
                               : sprite->display;

    if (!sprite->active && displayed && !held && x == position) {
        sprite->active = true;
        sprite->phase = 0;
    }
    if (!sprite->active) {
        return -1;
    }
    if (sprite->shift == 0 && sprite->pair == 0) {
        sprite->active = false;
        return -1;
    }
    /* A dot's value is taken as it starts: an expanded dot's second pixel repeats it. */
    const bool step = !held && (sprite->phase & 1u) == 0;
    if (step) {
        /* In the last pixel before it is held a multicolor sprite takes a single bit. */
        if (!multicolor || (first && pixel == 2)) {
            sprite->pair = (sprite->shift & 0x800000u) ? 2u : 0u;
        } else {
            if ((sprite->phase & 2u) == 0) {
                sprite->pair = (sprite->shift >> 22) & 3u;
            }
            sprite->phase ^= 2u;
        }
        sprite->shift <<= 1;
    }
    if (!held) {
        sprite->phase = expanded ? sprite->phase ^ 1u : sprite->phase & ~1u;
    }
    if (sprite->pair == 1) {
        color = REG_SPRITE_MC0;
    } else if (sprite->pair == 2) {
        color = (int)(REG_SPRITE_COLOR0 + n);
    } else if (sprite->pair == 3) {
        color = REG_SPRITE_MC1;
    }
    return color;
}

static void commit_collisions(C64VicII* vic) {
    if (vic->sprite_collisions_drawn != 0) {
        if (vic->sprite_collisions == 0) {
            vic->irq_latch |= IRQ_SPRITE;
        }
        vic->sprite_collisions |= vic->sprite_collisions_drawn;
        vic->sprite_collisions_drawn = 0;
    }
    if (vic->background_collisions_drawn != 0) {
        if (vic->background_collisions == 0) {
            vic->irq_latch |= IRQ_BACKGROUND;
        }
        vic->background_collisions |= vic->background_collisions_drawn;
        vic->background_collisions_drawn = 0;
    }
}

/* Puts the sprites over the graphics pixel and records collisions. */
static unsigned add_sprites(C64VicII* vic, unsigned x, Dot graphics) {
    unsigned present = 0;
    unsigned color = graphics.color;
    bool decided = false;

    for (unsigned n = 0; n < 8; n++) {
        const C64VicSprite* sprite = &vic->sprites[n];
        int dot;

        /* Most sprites are neither running nor able to start: skip them, unless this is one of the
         * cycles that reload them. */
        if (!sprite->active && !sprite->display && !sprite->was_displayed &&
            vic->table[vic->cycle - 1].sprite_tail != (int)n) {
            continue;
        }
        dot = sprite_dot(vic, n, x);
        if (dot < 0) {
            continue;
        }
        present |= 1u << n;
        /* The lowest-numbered sprite wins, even when it then hides behind the foreground. */
        if (!decided) {
            decided = true;
            if (!graphics.foreground || (vic->sprite_priority & (1u << n)) == 0) {
                color = (unsigned)dot;
            }
        }
    }
    if (present != 0) {
        if (present & (present - 1u)) {
            vic->sprite_collisions_drawn |= (C64Byte)present;
        }
        if (graphics.foreground) {
            vic->background_collisions_drawn |= (C64Byte)present;
        }
    }
    return color;
}

/* A held register takes the bits being set from one pixel and those being cleared from another. */
static void take_bits(C64Byte* held, C64Byte written, unsigned p, unsigned set, unsigned clear) {
    if (p == set) {
        *held |= written;
    }
    if (p == clear) {
        *held &= written;
    }
}

/* A multicolor change also clears the flop that pairs the data bits. */
static void take_multicolor(C64VicII* vic) {
    const C64Byte changed = vic->sprite_multicolor ^ vic->registers[REG_MULTICOLOR];

    vic->sprite_multicolor = vic->registers[REG_MULTICOLOR];
    for (unsigned n = 0; n < 8; n++) {
        if ((changed & (1u << n)) != 0) {
            vic->sprites[n].phase |= 2u;
        }
    }
}

/* Finishes pixel p of the current cycle. Pixels 4 to 7 are finished after the CPU's turn, so a
 * write in the cycle reaches the sequencers from the pixel given here, as measured against the
 * VICE "spritesplit" reference images. */
static void sprite_pixel(C64VicII* vic, unsigned p, Dot graphics, bool border) {
    const unsigned x = vic->table[vic->cycle - 1].x + p;

    take_bits(&vic->sprite_priority, vic->registers[REG_PRIORITY], p, 6, 6);
    if (p == 7) {
        take_multicolor(vic);
    }
    take_bits(&vic->sprite_expand_x, vic->registers[REG_EXPAND_X], p, 6, 6);
    const unsigned color = add_sprites(vic, x, graphics);
    vic->pending[p] = (uint8_t)(border ? (unsigned)REG_BORDER_COLOR : color);
}

static void finish_tail(C64VicII* vic) {
    if (!vic->tail) {
        return;
    }
    vic->tail = false;
    for (unsigned n = 0; n < C64_VIC_TAIL; n++) {
        const Dot graphics = { vic->tail_color[n], ((vic->tail_foreground >> n) & 1u) != 0 };
        sprite_pixel(vic, 8 - C64_VIC_TAIL + n, graphics, ((vic->tail_border >> n) & 1u) != 0);
    }
}

/* The vertical border's two comparisons. A match of the bottom line in any cycle is remembered and
 * closes the border at the next left edge or end of line; the top line opens it at once. */
static void vertical_compare(C64VicII* vic) {
    const bool rows25 = (vic->registers[REG_CONTROL1] & 0x08u) != 0;

    if (vic->line == (rows25 ? 251u : 247u)) {
        vic->vertical_set = true;
    } else if (vic->line == (rows25 ? 51u : 55u) && (vic->registers[REG_CONTROL1] & 0x10u)) {
        vic->vertical_border = vic->vertical_set = false;
    }
}

static void vertical_border(C64VicII* vic) {
    vertical_compare(vic);
    if (vic->vertical_set) {
        vic->vertical_border = true;
    }
}

static unsigned color_of(const C64Byte* registers, unsigned source) {
    return (source & FIXED) ? source & 0x0Fu : registers[source] & 0x0Fu;
}

/* Writes the last cycle's pixels, now that the CPU has had its turn. */
static void output_pending(C64VicII* vic) {
    if (vic->pending_out == NULL) {
        return;
    }
    for (unsigned p = 0; p < 8; p++) {
        const int column = vic->pending_column + (int)p;
        const unsigned color =
            color_of(p == 0 ? vic->pending_old : vic->registers, vic->pending[p]);

        if (column >= 0 && column < C64_VIC_FRAME_WIDTH) {
            memcpy(vic->pending_out + 4 * column, &vic->palette[color], 4);
        }
    }
}

int c64_vicii_column(unsigned cycle) {
    return (int)(8 * (cycle - 1)) - FIRST_COLUMN_PIXEL;
}

static void draw_cycle(C64VicII* vic, const C64VicCycle* cycle) {
    const unsigned row = (vic->line + vic->lines - vic->first_line) % vic->lines;
    const int column = c64_vicii_column(vic->cycle);
    const unsigned scroll = vic->registers[REG_CONTROL2] & 7u;
    const bool columns40 = (vic->registers[REG_CONTROL2] & 0x08u) != 0;
    const unsigned left = columns40 ? 24 : 31;
    const unsigned right = columns40 ? 344 : 335;
    vic->pending_out = NULL;
    if (vic->pixels != NULL && row < vic->height) {
        vic->pending_out = vic->pixels + 4u * row * C64_VIC_FRAME_WIDTH;
        vic->pending_row = row;
    }
    vic->pending_column = column;
    memcpy(vic->pending_old, vic->registers, sizeof vic->pending_old);
    vic->tail = true;
    vic->tail_foreground = vic->tail_border = 0;
    for (unsigned p = 0; p < 8; p++) {
        const unsigned x = cycle->x + p;
        Dot dot;

        /* What a write in this cycle needs to draw the last pixels again. */
        if (p == 8 - C64_VIC_TAIL) {
            vic->late_shift = vic->shift;
            vic->late_matrix = vic->shift_matrix;
            vic->late_phase = vic->shift_phase;
            vic->late_pair = vic->shift_pair;
            vic->late_scroll = scroll;
            vic->late_data = vic->g_data;
            vic->late_cell = vic->vertical_border ? vic->shift_matrix : vic->g_matrix;
        }
        if (p == scroll) {
            load_shifter(vic, vic->g_data,
                         vic->vertical_border ? vic->shift_matrix : vic->g_matrix);
        }
        if (x == right) {
            vic->main_border = true;
        }
        if (x == left) {
            vertical_border(vic);
            if (!vic->vertical_border) {
                vic->main_border = false;
            }
        }
        /* A new X position is compared from the cycle after the write. */
        if (p == 0) {
            for (unsigned n = 0; n < 8; n++) {
                vic->sprite_x[n] = vic->registers[2 * n];
            }
            vic->sprite_x_msb = vic->registers[REG_SPRITE_X_MSB];
        }
        /* The vertical border blanks the graphics bits. Their color still follows the mode, which
         * shows where the side border is open. */
        if (vic->vertical_border) {
            vic->shift = 0;
            vic->shift_pair = 0;
        }
        dot =
            graphics_dot(vic, mode_of(vic->registers[REG_CONTROL1], vic->registers[REG_CONTROL2]));
        if (p < 8 - C64_VIC_TAIL) {
            sprite_pixel(vic, p, dot, vic->main_border);
        } else {
            const unsigned n = p - (8 - C64_VIC_TAIL);
            vic->tail_color[n] = (uint8_t)dot.color;
            vic->tail_foreground |= (uint8_t)((unsigned)dot.foreground << n);
            vic->tail_border |= (uint8_t)((unsigned)vic->main_border << n);
        }
    }
}

/* Checks that see what the CPU wrote in the cycle now ending. */
static void finish_cycle(C64VicII* vic) {
    if (vic->line == FIRST_BAD_LINE && (vic->registers[REG_CONTROL1] & 0x10u) != 0) {
        vic->den_seen = true;
    }
    /* A write in the line's last cycle reaches the comparison with the next line's number, except
     * at the top, where it is compared with this one. */
    if (vic->cycle != vic->cycles_per_line) {
        vertical_compare(vic);
    } else if (vic->line == 51u || vic->line == 55u) {
        vertical_compare(vic);
    }
}

void c64_vicii_tick(C64VicII* vic) {
    const C64VicCycle* cycle;
    unsigned actions;
    unsigned sprite_dma = 0;

    finish_tail(vic);
    commit_collisions(vic);
    output_pending(vic);
    finish_cycle(vic);
    advance_position(vic);
    cycle = &vic->table[vic->cycle - 1];
    actions = cycle->actions;
    check_raster_interrupt(vic);
    /* The top line is also compared as it starts, before a write in its first cycle can clear
     * DEN. */
    if (vic->cycle == 1) {
        vertical_border(vic);
    }
    /* A light pen input still low as the frame starts latches again, at a fixed position. */
    if (vic->line == 0 && vic->cycle == 2 && !vic->lp_line && !vic->lp_triggered) {
        latch_light_pen(vic, vic->cycles_per_line == 63 ? 2u * 0xD1u : 2u * 0xD5u, 0);
    }
    const bool display = vic->display_state;
    check_bad_line(vic);
    video_matrix_logic(vic, actions);
    if (actions & (C64_VIC_MC_BASE | C64_VIC_EXPAND | C64_VIC_DMA_CHECK | C64_VIC_SPRITE_ON)) {
        sprite_logic(vic, actions);
    }

    /* First half of the cycle. */
    if (cycle->sprite_ptr >= 0) {
        C64VicSprite* sprite = &vic->sprites[cycle->sprite_ptr];
        vic->data_bus = fetch(vic, matrix_base(vic) | 0x3F8u | (unsigned)cycle->sprite_ptr);
        sprite->pointer = vic->data_bus;
    } else if (cycle->sprite_tail >= 0 && vic->sprites[cycle->sprite_tail].dma) {
        C64VicSprite* sprite = &vic->sprites[cycle->sprite_tail];
        load_sprite_byte(vic, sprite, false);
        vic->data_bus = (C64Byte)sprite->data;
    } else if (actions & C64_VIC_G_ACCESS) {
        graphics_access(vic, display);
    } else if (actions & C64_VIC_REFRESH) {
        /* DRAM refresh counts down through page $3F, starting over each frame. */
        vic->data_bus = fetch(vic, 0x3F00u | vic->refresh--);
    } else {
        vic->data_bus = fetch(vic, 0x3FFF); /* idle */
    }

    /* Second half. */
    vic->ba_age = vic->ba ? vic->ba_age + 1u : 0u; /* vic->ba still describes the last cycle */
    if (vic->bad_line && (actions & C64_VIC_C_ACCESS)) {
        matrix_access(vic);
    }
    /* Without DMA the data registers still load, from whatever is on the bus. */
    if (cycle->sprite_ptr >= 0) {
        C64VicSprite* sprite = &vic->sprites[cycle->sprite_ptr];
        if (sprite->dma) {
            load_sprite_byte(vic, sprite, true);
        } else {
            sprite->data = (uint32_t)vic->memory.cpu_bus(vic->memory.context) << 16;
        }
    }
    if (cycle->sprite_tail >= 0) {
        C64VicSprite* sprite = &vic->sprites[cycle->sprite_tail];
        if (sprite->dma) {
            load_sprite_byte(vic, sprite, true);
        } else {
            sprite->data = (sprite->data & 0xFF0000u) | ((uint32_t)vic->data_bus << 8) |
                           vic->memory.cpu_bus(vic->memory.context);
        }
    }

    draw_cycle(vic, cycle);
    /* The last cycle compares too, before the CPU's write in it can change the answer. */
    if (vic->cycle == vic->cycles_per_line) {
        vertical_border(vic);
    }
    vic->control1_before = vic->registers[REG_CONTROL1];
    vic->g_data = vic->g_next_data;
    vic->g_matrix = vic->g_next_matrix;
    vic->g_next_data = 0;

    for (unsigned n = 0; n < 8; n++) {
        sprite_dma |= vic->sprites[n].dma ? 1u << n : 0u;
    }
    vic->ba = (vic->bad_line && (actions & C64_VIC_BA_LINE)) || (cycle->sprite_ba & sprite_dma);

    if (vic->cycle == vic->cycles_per_line &&
        vic->line == (vic->first_line + vic->height - 1) % vic->lines) {
        finish_tail(vic);
        output_pending(vic);
        vic->pending_out = NULL;
        vic->frame_done = true;
    }
}

/* ---- save states ---- */

#define NO_ROW 0xFFFFFFFFu
/* pending_column is signed; it is saved with this added. */
#define COLUMN_BIAS 1024
#define COLUMN_LIMIT 2048u
/* A color source is a register (below $40) or FIXED plus a color (below $50). */
#define COLOR_SOURCE_LIMIT (FIXED + 0x10u)

void c64_vicii_save_state(const C64VicII* vic, C64StateWriter* writer) {
    c64_state_put_u32(writer, vic->cycle);
    c64_state_put_u32(writer, vic->line);
    c64_state_put_bytes(writer, vic->registers, sizeof vic->registers);
    c64_state_put_u32(writer, vic->compare_line);
    c64_state_put_bool(writer, vic->raster_match);
    c64_state_put_u8(writer, vic->irq_latch);
    c64_state_put_u8(writer, vic->sprite_collisions);
    c64_state_put_u8(writer, vic->background_collisions);

    c64_state_put_bool(writer, vic->den_seen);
    c64_state_put_bool(writer, vic->bad_line);
    c64_state_put_bool(writer, vic->display_state);
    c64_state_put_u32(writer, vic->vc);
    c64_state_put_u32(writer, vic->vc_base);
    c64_state_put_u32(writer, vic->vmli);
    c64_state_put_u32(writer, vic->rc);
    for (unsigned i = 0; i < 40; i++) {
        c64_state_put_u16(writer, vic->matrix[i]);
    }
    c64_state_put_u8(writer, vic->g_data);
    c64_state_put_u16(writer, vic->g_matrix);
    c64_state_put_u8(writer, vic->g_next_data);
    c64_state_put_u16(writer, vic->g_next_matrix);
    c64_state_put_u8(writer, vic->shift);
    c64_state_put_u16(writer, vic->shift_matrix);
    c64_state_put_u32(writer, vic->shift_phase);
    c64_state_put_u32(writer, vic->shift_pair);
    c64_state_put_bool(writer, vic->main_border);
    c64_state_put_bool(writer, vic->vertical_border);

    c64_state_put_bytes(writer, vic->pending, sizeof vic->pending);
    c64_state_put_u32(writer, vic->pending_out != NULL ? (uint32_t)vic->pending_row : NO_ROW);
    c64_state_put_u32(writer, (uint32_t)(vic->pending_column + COLUMN_BIAS));
    c64_state_put_bytes(writer, vic->pending_old, sizeof vic->pending_old);

    for (unsigned n = 0; n < 8; n++) {
        const C64VicSprite* sprite = &vic->sprites[n];

        c64_state_put_bool(writer, sprite->dma);
        c64_state_put_bool(writer, sprite->display);
        c64_state_put_bool(writer, sprite->expand_ff);
        c64_state_put_u8(writer, sprite->mc);
        c64_state_put_u8(writer, sprite->mc_base);
        c64_state_put_u8(writer, sprite->pointer);
        c64_state_put_u32(writer, sprite->data);
        c64_state_put_bool(writer, false); /* unused: kept so the layout does not change */
        c64_state_put_u32(writer, sprite->shift);
        c64_state_put_u32(writer, sprite->active ? 1u : 0u);
        c64_state_put_u32(writer, sprite->phase);
        c64_state_put_u32(writer, sprite->pair);
    }
    c64_state_put_u8(writer, vic->data_bus);
    c64_state_put_bool(writer, vic->ba);
    c64_state_put_u32(writer, vic->ba_age);
    c64_state_put_bool(writer, vic->lp_line);
    c64_state_put_bool(writer, vic->lp_triggered);
    c64_state_put_bytes(writer, vic->sprite_x, sizeof vic->sprite_x);
    c64_state_put_u8(writer, vic->sprite_x_msb);
    c64_state_put_u8(writer, vic->sprite_priority);
    c64_state_put_u8(writer, vic->sprite_multicolor);
    c64_state_put_u8(writer, vic->sprite_expand_x);
    c64_state_put_bool(writer, vic->tail);
    c64_state_put_bytes(writer, vic->tail_color, sizeof vic->tail_color);
    c64_state_put_u8(writer, vic->tail_foreground);
    c64_state_put_u8(writer, vic->tail_border);
    c64_state_put_bool(writer, vic->vertical_set); /* version 2 had a tail flag here */
    c64_state_put_u8(writer, vic->sprite_collisions_drawn);
    c64_state_put_u8(writer, vic->background_collisions_drawn);
    c64_state_put_u8(writer, vic->control1_before); /* added in version 5 */
    c64_state_put_u8(writer, vic->refresh);         /* added in version 6 */
}

/* Version 1 counted a sprite's pixels and read the sprite registers as they were written. */
static void upgrade_version_1_sprites(C64VicII* vic) {
    for (unsigned n = 0; n < 8; n++) {
        const bool expanded = (vic->registers[REG_EXPAND_X] & (1u << n)) != 0;
        C64VicSprite* sprite = &vic->sprites[n];

        sprite->phase = expanded ? sprite->phase & 3u : (sprite->phase & 1u) << 1;
        vic->sprite_x[n] = vic->registers[2 * n];
    }
    vic->sprite_x_msb = vic->registers[REG_SPRITE_X_MSB];
    vic->sprite_priority = vic->registers[REG_PRIORITY];
    vic->sprite_multicolor = vic->registers[REG_MULTICOLOR];
    vic->sprite_expand_x = vic->registers[REG_EXPAND_X];
    vic->tail = false;
}

bool c64_vicii_load_state(C64VicII* vic, C64StateReader* reader, uint16_t version) {
    uint32_t row;

    vic->cycle = c64_state_get_u32_max(reader, vic->cycles_per_line);
    vic->line = c64_state_get_u32_max(reader, vic->lines - 1u);
    c64_state_get_bytes(reader, vic->registers, sizeof vic->registers);
    vic->compare_line = c64_state_get_u32_max(reader, 0x1FFu);
    vic->raster_match = c64_state_get_bool(reader);
    vic->irq_latch = c64_state_get_u8(reader);
    vic->sprite_collisions = c64_state_get_u8(reader);
    vic->background_collisions = c64_state_get_u8(reader);

    vic->den_seen = c64_state_get_bool(reader);
    vic->bad_line = c64_state_get_bool(reader);
    vic->display_state = c64_state_get_bool(reader);
    vic->vc = c64_state_get_u32_max(reader, 0x3FFu);
    vic->vc_base = c64_state_get_u32_max(reader, 0x3FFu);
    vic->vmli = c64_state_get_u32_max(reader, 39);
    vic->rc = c64_state_get_u32_max(reader, 7);
    for (unsigned i = 0; i < 40; i++) {
        vic->matrix[i] = c64_state_get_u16(reader);
    }
    vic->g_data = c64_state_get_u8(reader);
    vic->g_matrix = c64_state_get_u16(reader);
    vic->g_next_data = c64_state_get_u8(reader);
    vic->g_next_matrix = c64_state_get_u16(reader);
    vic->shift = c64_state_get_u8(reader);
    vic->shift_matrix = c64_state_get_u16(reader);
    vic->shift_phase = c64_state_get_u32(reader);
    vic->shift_pair = c64_state_get_u32_max(reader, 3);
    vic->main_border = c64_state_get_bool(reader);
    vic->vertical_border = c64_state_get_bool(reader);

    c64_state_get_bytes(reader, vic->pending, sizeof vic->pending);
    for (unsigned i = 0; i < 8; i++) {
        if (vic->pending[i] >= COLOR_SOURCE_LIMIT) {
            reader->error = true;
        }
    }
    row = c64_state_get_u32(reader);
    if (row != NO_ROW && row >= vic->height) {
        reader->error = true;
    }
    vic->pending_column = (int)c64_state_get_u32_max(reader, COLUMN_LIMIT) - COLUMN_BIAS;
    c64_state_get_bytes(reader, vic->pending_old, sizeof vic->pending_old);

    for (unsigned n = 0; n < 8; n++) {
        C64VicSprite* sprite = &vic->sprites[n];

        sprite->dma = c64_state_get_bool(reader);
        sprite->display = c64_state_get_bool(reader);
        sprite->expand_ff = c64_state_get_bool(reader);
        sprite->mc = c64_state_get_u8_max(reader, 63);
        sprite->mc_base = c64_state_get_u8_max(reader, 63);
        sprite->pointer = c64_state_get_u8(reader);
        sprite->data = c64_state_get_u32_max(reader, 0xFFFFFFu);
        (void)c64_state_get_bool(reader);
        sprite->shift = c64_state_get_u32(reader);
        /* Older states count the dots left, at most 25. */
        sprite->active = c64_state_get_u32_max(reader, 25) != 0;
        sprite->phase = c64_state_get_u32(reader);
        sprite->pair = c64_state_get_u32_max(reader, 3);
    }
    vic->data_bus = c64_state_get_u8(reader);
    vic->ba = c64_state_get_bool(reader);
    vic->ba_age = c64_state_get_u32(reader);
    vic->lp_line = version < 2 || c64_state_get_bool(reader);
    vic->lp_triggered = version >= 2 && c64_state_get_bool(reader);
    if (version < 2) {
        upgrade_version_1_sprites(vic);
    } else {
        c64_state_get_bytes(reader, vic->sprite_x, sizeof vic->sprite_x);
        vic->sprite_x_msb = c64_state_get_u8(reader);
        vic->sprite_priority = c64_state_get_u8(reader);
        vic->sprite_multicolor = c64_state_get_u8(reader);
        vic->sprite_expand_x = c64_state_get_u8(reader);
        vic->tail = c64_state_get_bool(reader);
        c64_state_get_bytes(reader, vic->tail_color, sizeof vic->tail_color);
        for (unsigned n = 0; n < C64_VIC_TAIL; n++) {
            if (vic->tail_color[n] >= COLOR_SOURCE_LIMIT) {
                reader->error = true;
            }
        }
        vic->tail_foreground = c64_state_get_u8(reader);
        vic->tail_border = c64_state_get_u8(reader);
        const C64Byte flag = c64_state_get_u8(reader);
        vic->vertical_set = version >= 3 ? flag != 0 : vic->vertical_border;
    }
    vic->sprite_collisions_drawn = version >= 4 ? c64_state_get_u8(reader) : 0;
    vic->background_collisions_drawn = version >= 4 ? c64_state_get_u8(reader) : 0;
    vic->control1_before = version >= 5 ? c64_state_get_u8(reader) : vic->registers[REG_CONTROL1];
    vic->refresh = version >= 6 ? c64_state_get_u8(reader) : 0xFF;
    if (version < 2) {
        vic->vertical_set = vic->vertical_border;
    }
    if (reader->error) {
        return false;
    }
    vic->frame_done = false;
    vic->pending_out = NULL;
    if (row != NO_ROW && vic->pixels != NULL) {
        vic->pending_out = vic->pixels + 4u * row * C64_VIC_FRAME_WIDTH;
        vic->pending_row = row;
    }
    return true;
}
