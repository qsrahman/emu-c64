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

static void start(bool ntsc) {
    const C64VicMemory memory = { read_memory, read_color, NULL };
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
    RUN_TEST(test_frame_exchange);
}
