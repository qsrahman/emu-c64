/* The VIC-II on its own, with plain arrays for memory: timing, interrupts and the frame
 * exchange. */
#include <string.h>

#include "suites.h"
#include "unity.h"
#include "video/frames.h"
#include "video/vicii.h"

static C64Byte memory_bytes[0x4000];
static C64VicII vic;

static C64Byte read_memory(void* context, C64Word address) {
    (void)context;
    return memory_bytes[address];
}

static C64Byte read_color(void* context, C64Word index) {
    (void)context;
    (void)index;
    return 1;
}

static C64Byte read_cpu_bus(void* context) {
    (void)context;
    return 0x0A;
}

static void start(bool ntsc) {
    const C64VicMemory memory = { read_memory, read_color, read_cpu_bus, NULL };
    memset(memory_bytes, 0, sizeof memory_bytes);
    c64_vicii_init(&vic, ntsc, &memory);
}

static unsigned frame_cycles(void) {
    return vic.cycles_per_line * vic.lines;
}

/* Cycles of one frame in which BA is low, after a first frame to settle. */
static unsigned ba_cycles(void) {
    unsigned count = 0;

    for (unsigned i = 0; i < frame_cycles(); i++) {
        c64_vicii_tick(&vic);
    }
    for (unsigned i = 0; i < frame_cycles(); i++) {
        c64_vicii_tick(&vic);
        count += vic.ba;
    }
    return count;
}

static void test_bad_lines_take_the_bus(void) {
    for (int ntsc = 0; ntsc < 2; ntsc++) {
        start(ntsc);
        TEST_ASSERT_EQUAL_UINT(0, ba_cycles()); /* display off */
        c64_vicii_write(&vic, 0x11, 0x1B);
        /* 25 bad lines, BA low in cycles 12 to 54 of each. */
        TEST_ASSERT_EQUAL_UINT(25 * 43, ba_cycles());
    }
}

static void test_sprites_take_the_bus(void) {
    start(false);
    c64_vicii_write(&vic, 0x15, 0x01);
    c64_vicii_write(&vic, 0x01, 100);
    /* 21 lines of one sprite: three cycles of warning and two of access. */
    TEST_ASSERT_EQUAL_UINT(21 * 5, ba_cycles());
    c64_vicii_write(&vic, 0x17, 0x01); /* twice as tall */
    TEST_ASSERT_EQUAL_UINT(42 * 5, ba_cycles());
}

static void test_raster_interrupt(void) {
    start(false);
    c64_vicii_write(&vic, 0x12, 100);
    c64_vicii_write(&vic, 0x1A, 0x01);
    unsigned ticks = 0;
    while (!c64_vicii_irq(&vic) && ticks < 2 * frame_cycles()) {
        c64_vicii_tick(&vic);
        ticks++;
    }
    TEST_ASSERT_EQUAL_UINT(100, vic.line);
    TEST_ASSERT_EQUAL_UINT(1, vic.cycle);
    TEST_ASSERT_EQUAL_HEX8(0xF1, c64_vicii_read(&vic, 0x19));
    c64_vicii_write(&vic, 0x19, 0x01); /* acknowledge */
    TEST_ASSERT_FALSE(c64_vicii_irq(&vic));
    c64_vicii_write(&vic, 0x12, 7);
    c64_vicii_write(&vic, 0x12, 100); /* setting it to the current line fires at once */
    TEST_ASSERT_TRUE(c64_vicii_irq(&vic));
}

static void test_registers_read_back(void) {
    start(false);
    c64_vicii_write(&vic, 0x20, 0x02);
    TEST_ASSERT_EQUAL_HEX8(0xF2, c64_vicii_read(&vic, 0x20));
    TEST_ASSERT_EQUAL_HEX8(0xF2, c64_vicii_read(&vic, 0x60)); /* mirrored */
    TEST_ASSERT_EQUAL_HEX8(0xC0, c64_vicii_read(&vic, 0x16));
    TEST_ASSERT_EQUAL_HEX8(0x01, c64_vicii_read(&vic, 0x18));
    TEST_ASSERT_EQUAL_HEX8(0xF0, c64_vicii_read(&vic, 0x1A));
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_vicii_read(&vic, 0x2F));
}

static void test_undriven_bus_holds_the_last_fetch(void) {
    start(false);
    memory_bytes[0x3FFF] = 0x5E;
    for (int i = 0; i < 11; i++) { /* cycle 11 is a refresh cycle: nothing to fetch */
        c64_vicii_tick(&vic);
    }
    TEST_ASSERT_EQUAL_HEX8(0x5E, vic.data_bus);
}

/* Runs until the chip is at the given cycle of a line; writes made now are that cycle's. */
static void run_to(unsigned line, unsigned cycle) {
    for (unsigned i = 0; i < 2 * frame_cycles() && !(vic.line == line && vic.cycle == cycle); i++) {
        c64_vicii_tick(&vic);
    }
    TEST_ASSERT_EQUAL_UINT(line, vic.line);
    TEST_ASSERT_EQUAL_UINT(cycle, vic.cycle);
}

static void test_a_color_write_shows_from_the_next_pixel(void) {
    static uint8_t pixels[C64_VIC_FRAME_WIDTH * 4 * 286];

    start(false);
    for (uint32_t i = 0; i < 16; i++) {
        vic.palette[i] = i;
    }
    vic.pixels = pixels;
    run_to(20, 20);
    c64_vicii_write(&vic, 0x20, 0x05);
    run_to(20, 23);
    /* Cycle 20's first pixel is 8 * 19 - 80 = 72 pixels into row 20 - 8. */
    const uint8_t* row = pixels + (size_t)12 * C64_VIC_FRAME_WIDTH * 4;
    TEST_ASSERT_EQUAL_UINT8(0, row[72 * 4]);
    TEST_ASSERT_EQUAL_UINT8(5, row[73 * 4]);
    TEST_ASSERT_EQUAL_UINT8(5, row[80 * 4]);
}

/* Idle graphics are background in text mode and black in bitmap mode, so the switch shows. */
static void test_a_mode_write_shows_from_the_fifth_pixel(void) {
    static uint8_t pixels[C64_VIC_FRAME_WIDTH * 4 * 286];

    start(false);
    for (uint32_t i = 0; i < 16; i++) {
        vic.palette[i] = i;
    }
    vic.pixels = pixels;
    c64_vicii_write(&vic, 0x11, 0x1B);
    c64_vicii_write(&vic, 0x16, 0x08);
    c64_vicii_write(&vic, 0x21, 0x05);
    run_to(0, 1);
    run_to(100, 20); /* below the last bad line's reach after the first frame's top */
    c64_vicii_write(&vic, 0x11, 0x3B);
    run_to(100, 23);
    const uint8_t* row = pixels + (size_t)92 * C64_VIC_FRAME_WIDTH * 4;
    TEST_ASSERT_EQUAL_UINT8(5, row[75 * 4]);
    TEST_ASSERT_EQUAL_UINT8(0, row[76 * 4]);
}

static void pulse_light_pen(void) {
    c64_vicii_set_light_pen(&vic, false);
    c64_vicii_set_light_pen(&vic, true);
}

static void test_the_light_pen_latches_once_per_frame(void) {
    start(false);
    run_to(100, 20);
    pulse_light_pen();
    /* The position one cycle on: X 8 * (21 - 14), plus the latch's four pixels, halved. */
    TEST_ASSERT_EQUAL_UINT8(30, c64_vicii_peek(&vic, 0x13));
    TEST_ASSERT_EQUAL_UINT8(100, c64_vicii_peek(&vic, 0x14));
    TEST_ASSERT_BITS_HIGH(0x08, c64_vicii_peek(&vic, 0x19));
    run_to(120, 20);
    pulse_light_pen();
    TEST_ASSERT_EQUAL_UINT8(100, c64_vicii_peek(&vic, 0x14));
    run_to(311, 20);
    pulse_light_pen(); /* the last line takes none */
    TEST_ASSERT_EQUAL_UINT8(100, c64_vicii_peek(&vic, 0x14));
}

static void test_a_light_pen_held_low_latches_as_the_frame_starts(void) {
    start(false);
    run_to(100, 20);
    c64_vicii_set_light_pen(&vic, false);
    run_to(0, 2);
    TEST_ASSERT_EQUAL_UINT8(0xD1, c64_vicii_peek(&vic, 0x13));
    TEST_ASSERT_EQUAL_UINT8(0, c64_vicii_peek(&vic, 0x14));
}

static void test_the_raster_counter_returns_to_0_a_cycle_late(void) {
    start(false);
    run_to(0, 1);
    TEST_ASSERT_EQUAL_UINT8(311 & 0xFF, c64_vicii_peek(&vic, 0x12));
    run_to(0, 2);
    TEST_ASSERT_EQUAL_UINT8(0, c64_vicii_peek(&vic, 0x12));
}

/* A solid sprite is its own color while single color, and multicolor 1 once switched. */
static void test_a_sprite_multicolor_write_shows_after_its_cycle(void) {
    static uint8_t pixels[C64_VIC_FRAME_WIDTH * 4 * 286];

    start(false);
    for (uint32_t i = 0; i < 16; i++) {
        vic.palette[i] = i;
    }
    vic.pixels = pixels;
    memory_bytes[0x3F8] = 1;
    memset(memory_bytes + 0x40, 0xFF, 64);
    c64_vicii_write(&vic, 0x00, 40);
    c64_vicii_write(&vic, 0x01, 100);
    c64_vicii_write(&vic, 0x11, 0x1B);
    c64_vicii_write(&vic, 0x15, 0x01);
    c64_vicii_write(&vic, 0x26, 0x04);
    c64_vicii_write(&vic, 0x27, 0x03);
    run_to(0, 1);
    run_to(102, 20);
    c64_vicii_write(&vic, 0x1C, 0x01);
    run_to(102, 23);
    const uint8_t* row = pixels + (size_t)94 * C64_VIC_FRAME_WIDTH * 4;
    /* The write reaches the sequencer at the eighth pixel, which still holds the dot it had. */
    TEST_ASSERT_EQUAL_UINT8(3, row[(72 + 7) * 4]);
    TEST_ASSERT_EQUAL_UINT8(4, row[(72 + 8) * 4]);
}

/* Draws a second frame with one solid sprite of color 3 at Y 100, and returns the pixels of the
 * sprite's color in the given raster line: their number, and the X of the first. */
static unsigned sprite_pixels(unsigned n, unsigned x, unsigned line, unsigned* first) {
    static uint8_t pixels[C64_VIC_FRAME_WIDTH * 4 * 286];
    unsigned count = 0;

    start(false);
    for (uint32_t i = 0; i < 16; i++) {
        vic.palette[i] = i;
    }
    vic.pixels = pixels;
    memory_bytes[0x3F8 + n] = 1;
    memset(memory_bytes + 0x40, 0xFF, 64);
    c64_vicii_write(&vic, 2 * n, (C64Byte)x);
    c64_vicii_write(&vic, 0x10, (C64Byte)((x >> 8) << n));
    c64_vicii_write(&vic, 2 * n + 1, 100);
    c64_vicii_write(&vic, 0x11, 0x1B);
    c64_vicii_write(&vic, 0x15, (C64Byte)(1u << n));
    c64_vicii_write(&vic, 0x27 + n, 0x03);
    c64_vicii_write(&vic, 0x16, 0x08); /* 40 columns */
    run_to(0, 1);
    run_to(0, 2); /* into the second frame, with the sprite's last row still loaded */
    run_to(311, 63);
    run_to(line, 56);
    c64_vicii_write(&vic, 0x16, 0x00); /* 38 columns just in time: the right border stays open */
    run_to(line + 2, 1);
    const uint8_t* row = pixels + (size_t)(line - vic.first_line) * C64_VIC_FRAME_WIDTH * 4;
    for (unsigned column = 0; column < C64_VIC_FRAME_WIDTH; column++) {
        if (row[column * 4] == 3) {
            if (count++ == 0) {
                *first = column - 24; /* sprite X 24 is framebuffer column 48 */
            }
        }
    }
    return count;
}

/* The chip cannot shift a sprite out, or start one, while it is fetching that sprite's data.
 * Sprite 0's fetch starts at X 352. */
static void test_a_sprite_stops_in_its_own_fetch(void) {
    unsigned first = 0;

    TEST_ASSERT_EQUAL_UINT(24, sprite_pixels(0, 200, 102, &first));
    TEST_ASSERT_EQUAL_UINT(200, first);
    TEST_ASSERT_EQUAL_UINT(17, sprite_pixels(0, 345, 102, &first)); /* up to X 361 */
    TEST_ASSERT_EQUAL_UINT(345, first);
    TEST_ASSERT_EQUAL_UINT(0, sprite_pixels(0, 356, 102, &first));
    TEST_ASSERT_EQUAL_UINT(0, sprite_pixels(0, 362, 102, &first));
    TEST_ASSERT_EQUAL_UINT(24, sprite_pixels(0, 367, 102, &first)); /* free again */
}

/* Display is turned on in cycle 58, too late for a sprite left of X 356 to show on the line its
 * Y matches, and turned off too late to hide it on the line after its last. */
static void test_sprite_display_changes_late_in_cycle_58(void) {
    unsigned first = 0;

    TEST_ASSERT_EQUAL_UINT(0, sprite_pixels(3, 355, 100, &first));
    TEST_ASSERT_NOT_EQUAL(0, sprite_pixels(3, 356, 100, &first));
    TEST_ASSERT_NOT_EQUAL(0, sprite_pixels(3, 355, 121, &first));
    TEST_ASSERT_EQUAL_UINT(0, sprite_pixels(3, 356, 121, &first));
}

static void test_the_border_opens_before_a_write_in_line_51_can_clear_den(void) {
    start(false);
    c64_vicii_write(&vic, 0x11, 0x1B);
    run_to(0, 1);
    run_to(51, 1);
    TEST_ASSERT_FALSE(vic.vertical_border);
    start(false);
    c64_vicii_write(&vic, 0x11, 0x1B);
    run_to(0, 1);
    run_to(50, 63);
    c64_vicii_write(&vic, 0x11, 0x0B);
    run_to(51, 2);
    TEST_ASSERT_TRUE(vic.vertical_border);
}

static void test_a_bottom_line_match_closes_the_border_later(void) {
    start(false);
    c64_vicii_write(&vic, 0x11, 0x1B);
    run_to(0, 1);
    run_to(247, 30);
    TEST_ASSERT_FALSE(vic.vertical_border);
    c64_vicii_write(&vic, 0x11, 0x13); /* 24 rows for a few cycles of line 247 */
    run_to(247, 34);
    c64_vicii_write(&vic, 0x11, 0x1B);
    run_to(248, 1);
    TEST_ASSERT_TRUE(vic.vertical_border);
}

static void test_a_sprite_is_shown_only_if_still_enabled(void) {
    for (unsigned enabled = 0; enabled < 2; enabled++) {
        start(false);
        c64_vicii_write(&vic, 0x01, 100);
        c64_vicii_write(&vic, 0x15, 0x01);
        run_to(100, 57); /* after both checks that start its memory accesses */
        c64_vicii_write(&vic, 0x15, (C64Byte)enabled);
        run_to(100, 59);
        TEST_ASSERT_TRUE(vic.sprites[0].dma);
        TEST_ASSERT_EQUAL(enabled != 0, vic.sprites[0].display);
    }
}

static void test_den_counts_in_any_cycle_of_line_48(void) {
    start(false);
    run_to(48, 63);
    c64_vicii_write(&vic, 0x11, 0x1B);
    run_to(51, 20);
    TEST_ASSERT_TRUE(vic.bad_line);
    TEST_ASSERT_TRUE(vic.ba);
}

/* A bad line forced in mid-line: the bus is not the chip's for three cycles. */
static void test_a_late_bad_line_reads_ff_at_first(void) {
    start(false);
    memory_bytes[0] = 0x07;
    c64_vicii_write(&vic, 0x11, 0x1B); /* bad lines at 51, 59, ... */
    run_to(52, 20);
    c64_vicii_write(&vic, 0x11, 0x1C); /* now line 52 is one too */
    run_to(52, 24);
    const unsigned first = vic.vmli - 3u;
    TEST_ASSERT_EQUAL_HEX16(0x0AFF, vic.matrix[first] & 0x0FFF);
    TEST_ASSERT_EQUAL_HEX16(0x0AFF, vic.matrix[first + 1] & 0x0FFF);
    TEST_ASSERT_TRUE((vic.matrix[first + 3] & 0xFF) != 0xFF);
}

static void test_sprite_crunch_mixes_the_counters(void) {
    start(false);
    c64_vicii_write(&vic, 0x17, 0x01);
    vic.sprites[0].expand_ff = false;
    vic.sprites[0].mc_base = 0x0F;
    vic.sprites[0].mc = 0x12;
    vic.cycle = 15;
    c64_vicii_write(&vic, 0x17, 0x00);
    TEST_ASSERT_EQUAL_HEX8((0x2A & (0x0F & 0x12)) | (0x15 & (0x0F | 0x12)), vic.sprites[0].mc);
}

/* Moving the compare line along with the raster, so that it never stops matching, interrupts
 * once. */
static void test_raster_compare_that_keeps_matching_does_not_repeat(void) {
    start(false);
    c64_vicii_write(&vic, 0x12, 100);
    c64_vicii_write(&vic, 0x1A, 0x01);
    run_to(100, 63);
    TEST_ASSERT_TRUE(c64_vicii_irq(&vic));
    c64_vicii_write(&vic, 0x19, 0x01);
    c64_vicii_write(&vic, 0x12, 101);
    run_to(101, 10);
    TEST_ASSERT_FALSE(c64_vicii_irq(&vic));
}

static void test_frame_exchange(void) {
    C64FrameExchange* frames = NULL;
    C64Error error = { 0 };
    C64VideoFrame frame;
    const C64VideoFrame layout = { .width = 4, .height = 1, .stride = 16 };

    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_frames_create(&frames, &error));
    TEST_ASSERT_FALSE(c64_frames_acquire(frames, &frame)); /* nothing yet */
    c64_frames_back(frames)[0] = 1;
    c64_frames_publish(frames, &layout);
    TEST_ASSERT_TRUE(c64_frames_acquire(frames, &frame));
    TEST_ASSERT_EQUAL_UINT8(1, frame.pixels[0]);
    TEST_ASSERT_EQUAL_UINT64(1, frame.sequence);
    TEST_ASSERT_FALSE(c64_frames_acquire(frames, &frame)); /* one lease at a time */

    /* The producer carries on without waiting, and never writes into the leased buffer. */
    for (uint8_t i = 2; i < 9; i++) {
        TEST_ASSERT_TRUE(c64_frames_back(frames) != frame.pixels);
        c64_frames_back(frames)[0] = i;
        c64_frames_publish(frames, &layout);
    }
    TEST_ASSERT_EQUAL_UINT8(1, frame.pixels[0]);
    c64_frames_release(frames);
    TEST_ASSERT_TRUE(c64_frames_acquire(frames, &frame)); /* only the newest survives */
    TEST_ASSERT_EQUAL_UINT8(8, frame.pixels[0]);
    c64_frames_release(frames);
    TEST_ASSERT_TRUE(c64_frames_acquire(frames, &frame)); /* the same one again */
    TEST_ASSERT_EQUAL_UINT64(8, frame.sequence);
    c64_frames_release(frames);
    c64_frames_destroy(frames);
    c64_frames_destroy(NULL);
}

void run_vicii_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_bad_lines_take_the_bus);
    RUN_TEST(test_sprites_take_the_bus);
    RUN_TEST(test_raster_interrupt);
    RUN_TEST(test_registers_read_back);
    RUN_TEST(test_undriven_bus_holds_the_last_fetch);
    RUN_TEST(test_a_color_write_shows_from_the_next_pixel);
    RUN_TEST(test_a_mode_write_shows_from_the_fifth_pixel);
    RUN_TEST(test_the_border_opens_before_a_write_in_line_51_can_clear_den);
    RUN_TEST(test_a_bottom_line_match_closes_the_border_later);
    RUN_TEST(test_a_sprite_is_shown_only_if_still_enabled);
    RUN_TEST(test_a_sprite_stops_in_its_own_fetch);
    RUN_TEST(test_sprite_display_changes_late_in_cycle_58);
    RUN_TEST(test_a_sprite_multicolor_write_shows_after_its_cycle);
    RUN_TEST(test_the_light_pen_latches_once_per_frame);
    RUN_TEST(test_a_light_pen_held_low_latches_as_the_frame_starts);
    RUN_TEST(test_the_raster_counter_returns_to_0_a_cycle_late);
    RUN_TEST(test_den_counts_in_any_cycle_of_line_48);
    RUN_TEST(test_a_late_bad_line_reads_ff_at_first);
    RUN_TEST(test_sprite_crunch_mixes_the_counters);
    RUN_TEST(test_raster_compare_that_keeps_matching_does_not_repeat);
    RUN_TEST(test_frame_exchange);
}
