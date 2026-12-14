/* What ends up on screen: the whole machine with synthetic ROMs, programmed by poking memory and
 * registers. Coordinates are relative to the 320x200 text window. */
#include <stdio.h>
#include <string.h>

#include "machine/machine.h"
#include "suites.h"
#include "unity.h"

#define SCREEN 0x0400
#define COLOR 0xD800
#define SPRITE_DATA 0x0340 /* block 13 */

static C64Machine* machine;
static C64FrameExchange* frames;
static C64VideoFrame frame;
static bool leased;
/* The BGRA values of the sixteen colors, learned by showing each as the border. */
static uint32_t palette[16];

static void poke(unsigned address, unsigned value) {
    c64_machine_poke(machine, (C64Word)address, (C64Byte)value);
}

static unsigned peek(unsigned address) {
    return c64_machine_peek(machine, (C64Word)address);
}

/* Runs two frames, so that the one shown was drawn entirely with the current setup. */
static void render(void) {
    C64Error error = { 0 };

    if (leased) {
        c64_frames_release(frames);
    }
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(machine, 2 * 63 * 312, &error));
    TEST_ASSERT_TRUE(c64_frames_acquire(frames, &frame));
    leased = true;
}

static int color_at(int x, int y) {
    const int column = (int)frame.display.x + x;
    const int row = (int)frame.display.y + y;
    uint32_t pixel;

    memcpy(&pixel, frame.pixels + (size_t)row * frame.stride + 4 * (size_t)column, 4);
    for (int i = 0; i < 16; i++) {
        if (palette[i] == pixel) {
            return i;
        }
    }
    return -1;
}

static void expect_color(int expected, int x, int y) {
    char label[40];
    (void)snprintf(label, sizeof label, "pixel %d,%d", x, y);
    TEST_ASSERT_EQUAL_INT_MESSAGE(expected, color_at(x, y), label);
}

/* A machine showing a blank standard text screen: blue background, light blue border. */
static void start(void) {
    static C64Byte basic[C64_BASIC_SIZE];
    static C64Byte kernal[C64_KERNAL_SIZE];
    static C64Byte chargen[C64_CHARGEN_SIZE];
    static const uint8_t fingerprint[C64_SHA256_SIZE];
    const C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };
    C64Error error = { 0 };

    memset(kernal, 0xEA, sizeof kernal);
    memcpy(kernal, (const C64Byte[]){ 0x78, 0x4C, 0x01, 0xE0 }, 4); /* SEI : JMP * */
    kernal[0x1FFC] = 0x00;
    kernal[0x1FFD] = 0xE0;
    memset(chargen, 0, sizeof chargen);
    memset(chargen + 8 * 1, 0xFF, 8); /* code 1: solid */
    memset(chargen + 8 * 2, 0x0F, 8); /* code 2: right half */
    memset(chargen + 8 * 3, 0x1B, 8); /* code 3: pairs 00 01 10 11 */

    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_create(&model, &machine, &error));
    (void)c64_machine_load_firmware(machine, C64_FIRMWARE_BASIC, basic, sizeof basic, fingerprint,
                                    &error);
    (void)c64_machine_load_firmware(machine, C64_FIRMWARE_KERNAL, kernal, sizeof kernal,
                                    fingerprint, &error);
    (void)c64_machine_load_firmware(machine, C64_FIRMWARE_CHARGEN, chargen, sizeof chargen,
                                    fingerprint, &error);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_frames_create(&frames, &error));
    c64_machine_set_frame_exchange(machine, frames);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_power_on(machine, &error));
    leased = false;

    poke(0xDD02, 0x03); /* VIC bank 0 */
    poke(0xDD00, 0x03);
    poke(0xD011, 0x1B);
    poke(0xD016, 0x08);
    poke(0xD018, 0x14); /* screen $0400, characters $1000 */
    poke(0xD021, 6);
    for (int i = 0; i < 16; i++) {
        poke(0xD020, (unsigned)i);
        render();
        memcpy(&palette[i], frame.pixels, 4);
    }
    poke(0xD020, 14);
}

static void stop(void) {
    if (leased) {
        c64_frames_release(frames);
        leased = false;
    }
    c64_machine_destroy(machine);
    c64_frames_destroy(frames);
    machine = NULL;
    frames = NULL;
}

/* Puts code with color into the text cell at column, row. */
static void put(int column, int row, unsigned code, unsigned color) {
    poke((unsigned)(SCREEN + 40 * row + column), code);
    poke((unsigned)(COLOR + 40 * row + column), color);
}

static void test_border_and_background(void) {
    start();
    render();
    TEST_ASSERT_EQUAL_UINT32(416, frame.width);
    TEST_ASSERT_EQUAL_UINT32(286, frame.height);
    expect_color(6, 0, 0);
    expect_color(6, 319, 199);
    expect_color(14, -1, 0);
    expect_color(14, 320, 199);
    expect_color(14, 0, -1);
    expect_color(14, 319, 200);
    stop();
}

static void test_standard_text(void) {
    start();
    put(0, 0, 1, 2);
    put(39, 24, 2, 5);
    render();
    expect_color(2, 0, 0);
    expect_color(2, 7, 7);
    expect_color(6, 8, 0);
    expect_color(6, 0, 8);
    expect_color(6, 312, 192); /* the left half of code 2 */
    expect_color(5, 316, 192);
    expect_color(5, 319, 199);
    stop();
}

static void test_multicolor_text(void) {
    start();
    poke(0xD016, 0x18);
    poke(0xD022, 2);
    poke(0xD023, 3);
    put(0, 0, 3, 8 + 5); /* color bit 3 selects multicolor */
    put(1, 0, 2, 5);     /* without it the cell is standard */
    render();
    expect_color(6, 0, 0);
    expect_color(2, 2, 0);
    expect_color(3, 4, 0);
    expect_color(5, 6, 0);
    expect_color(5, 7, 0);
    expect_color(6, 8, 0);
    expect_color(5, 12, 0);
    stop();
}

static void test_extended_color_text(void) {
    start();
    poke(0xD011, 0x5B);
    poke(0xD022, 2);
    poke(0xD024, 7);
    put(0, 0, 0x40 | 2, 5); /* top bits pick the background */
    put(1, 0, 0xC0 | 2, 5);
    render();
    expect_color(2, 0, 0);
    expect_color(5, 4, 0);
    expect_color(7, 8, 0);
    stop();
}

static void test_bitmap_modes(void) {
    start();
    poke(0xD018, 0x18); /* bitmap at $2000, matrix at $0400 */
    poke(0x2000, 0x1B); /* 00 01 10 11 */
    poke(SCREEN, 0x25); /* high nibble 2, low nibble 5 */
    poke(COLOR, 7);
    poke(0xD011, 0x3B);
    render();
    expect_color(5, 0, 0); /* bit 0 */
    expect_color(2, 3, 0); /* bit 1 */
    expect_color(5, 5, 0);
    expect_color(2, 7, 0);

    poke(0xD016, 0x18);
    render();
    expect_color(6, 0, 0);
    expect_color(2, 2, 0);
    expect_color(5, 4, 0);
    expect_color(7, 6, 0);

    poke(0xD011, 0x7B); /* bitmap with extended color is invalid: black */
    render();
    expect_color(0, 0, 0);
    expect_color(0, 6, 0);
    stop();
}

static void test_scrolling_and_narrow_borders(void) {
    start();
    put(0, 0, 1, 2);
    poke(0xD016, 0x08 | 3);
    poke(0xD011, 0x18 | 5); /* two lines below the default of 3 */
    render();
    expect_color(6, 2, 2);
    expect_color(2, 3, 2);
    expect_color(2, 10, 9);
    expect_color(6, 11, 2);

    poke(0xD016, 0x00); /* 38 columns */
    poke(0xD011, 0x13); /* 24 rows */
    render();
    expect_color(14, 6, 10);
    expect_color(6, 7, 10);
    expect_color(14, 311, 10);
    expect_color(14, 100, 3);
    expect_color(6, 100, 4);
    expect_color(14, 100, 196);

    poke(0xD011, 0x0B); /* display off: the border covers everything */
    render();
    expect_color(14, 100, 100);
    stop();
}

static void test_vic_bank_and_character_rom(void) {
    start();
    put(0, 0, 1, 2);
    poke(0xDD00, 0x02); /* bank 1 has no character ROM, only the RAM at $5000 */
    poke(0x4400, 1);
    poke(0x5008, 0x80);
    render();
    expect_color(2, 0, 0);
    expect_color(6, 1, 0);
    stop();
}

/* A solid 24x21 sprite n at the text window's top left corner. */
static void solid_sprite(unsigned n, unsigned color) {
    for (unsigned i = 0; i < 63; i++) {
        poke(SPRITE_DATA + i, 0xFF);
    }
    poke(SCREEN + 0x3F8 + n, SPRITE_DATA / 64);
    poke(0xD000 + 2 * n, 24);
    poke(0xD001 + 2 * n, 50);
    poke(0xD027 + n, color);
    poke(0xD015, peek(0xD015) | (1u << n));
}

static void test_sprite_position_and_expansion(void) {
    start();
    solid_sprite(0, 2);
    render();
    expect_color(2, 0, 0);
    expect_color(2, 23, 20);
    expect_color(6, 24, 0);
    expect_color(6, 0, 21);

    poke(0xD01D, 1);
    poke(0xD017, 1);
    render();
    expect_color(2, 47, 41);
    expect_color(6, 48, 0);
    expect_color(6, 0, 42);

    poke(0xD000, 0x40); /* with the ninth bit: X = 320, 296 pixels into the window */
    poke(0xD010, 1);
    render();
    expect_color(2, 296, 0);
    expect_color(14, 320, 0); /* the border covers sprites */
    stop();
}

static void test_multicolor_sprite(void) {
    start();
    solid_sprite(0, 2);
    for (unsigned i = 0; i < 63; i += 3) {
        poke(SPRITE_DATA + i, 0x1B); /* 00 01 10 11 */
    }
    poke(0xD025, 3);
    poke(0xD026, 7);
    poke(0xD01C, 1);
    render();
    expect_color(6, 0, 0);
    expect_color(3, 2, 0);
    expect_color(2, 4, 0);
    expect_color(7, 7, 0);
    stop();
}

static void test_sprite_priority_and_collisions(void) {
    start();
    put(0, 0, 2, 5); /* foreground on the right half of the first cell */
    solid_sprite(0, 2);
    render();
    expect_color(2, 4, 0);
    TEST_ASSERT_EQUAL_HEX8(0x01, peek(0xD01F));
    TEST_ASSERT_EQUAL_HEX8(0x00, peek(0xD01E));
    TEST_ASSERT_EQUAL_HEX8(0x02, peek(0xD019) & 0x06);

    poke(0xD01B, 1); /* behind the foreground */
    render();
    expect_color(2, 0, 0);
    expect_color(5, 4, 0);

    solid_sprite(1, 7);
    render();
    expect_color(5, 4, 0); /* sprite 0 still wins, and is still behind */
    expect_color(2, 8 - 8, 1);
    TEST_ASSERT_EQUAL_HEX8(0x03, peek(0xD01E));
    TEST_ASSERT_EQUAL_HEX8(0x04, peek(0xD019) & 0x04);
    stop();
}

/* A regression fixture: one screen with text, a scroll offset and overlapping sprites. If a
 * change to drawing is intended, check the picture with c64_frame before updating the hash. */
static void test_composed_frame_is_unchanged(void) {
    uint64_t hash = 0xCBF29CE484222325u; /* FNV-1a */

    start();
    for (int i = 0; i < 40; i++) {
        put(i, i % 25, 1u + (unsigned)(i % 3), (unsigned)(i % 16));
    }
    poke(0xD016, 0x1D); /* multicolor, scrolled five pixels */
    poke(0xD022, 2);
    poke(0xD023, 3);
    solid_sprite(0, 7);
    solid_sprite(3, 1);
    poke(0xD006, 36);
    poke(0xD01D, 0x08);
    poke(0xD01B, 0x08);
    render();
    for (uint32_t i = 0; i < frame.height * frame.stride; i++) {
        hash = (hash ^ frame.pixels[i]) * 0x100000001B3u;
    }
    TEST_ASSERT_EQUAL_HEX64(0xC4336F854898AC75u, hash);
    stop();
}

void run_video_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_border_and_background);
    RUN_TEST(test_standard_text);
    RUN_TEST(test_multicolor_text);
    RUN_TEST(test_extended_color_text);
    RUN_TEST(test_bitmap_modes);
    RUN_TEST(test_scrolling_and_narrow_borders);
    RUN_TEST(test_vic_bank_and_character_rom);
    RUN_TEST(test_sprite_position_and_expansion);
    RUN_TEST(test_multicolor_sprite);
    RUN_TEST(test_sprite_priority_and_collisions);
    RUN_TEST(test_composed_frame_is_unchanged);
}
