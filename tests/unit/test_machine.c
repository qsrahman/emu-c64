/* The machine with synthetic firmware: each ROM is filled with its own marker byte. */
#include <string.h>

#include "machine/machine.h"
#include "suites.h"
#include "unity.h"

#define BASIC_MARK 0xB0u
#define KERNAL_MARK 0xEAu /* NOP */
#define CHARGEN_MARK 0xC0u

static const uint8_t fingerprint[C64_SHA256_SIZE] = { 1 };
static C64Byte basic[C64_BASIC_SIZE];
static C64Byte kernal[C64_KERNAL_SIZE];
static C64Byte chargen[C64_CHARGEN_SIZE];
static C64Machine* machine;
static C64Error error;

static void load(C64FirmwareRole role, const void* bytes, size_t length) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK, c64_machine_load_firmware(machine, role, bytes, length, fingerprint, &error),
        error.message);
}

/* A new machine with firmware whose reset vector points at a jump-to-self at $E000. */
static void start(C64VideoStandard standard) {
    const C64MachineModel model = { standard, C64_SID_6581 };

    c64_machine_destroy(machine);
    memset(basic, BASIC_MARK, sizeof basic);
    memset(kernal, KERNAL_MARK, sizeof kernal);
    memset(chargen, CHARGEN_MARK, sizeof chargen);
    memcpy(kernal, (const C64Byte[]){ 0x4C, 0x00, 0xE0 }, 3); /* JMP $E000 */
    kernal[0x1FFC] = 0x00;
    kernal[0x1FFD] = 0xE0;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_create(&model, &machine, &error));
    load(C64_FIRMWARE_BASIC, basic, sizeof basic);
    load(C64_FIRMWARE_KERNAL, kernal, sizeof kernal);
    load(C64_FIRMWARE_CHARGEN, chargen, sizeof chargen);
}

static void power_on(void) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_machine_power_on(machine, &error),
                                  error.message);
}

static void run(uint64_t cycles) {
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(machine, cycles, &error));
}

static C64MachineSnapshot snapshot(void) {
    C64MachineSnapshot result;
    c64_machine_get_snapshot(machine, &result);
    return result;
}

static void stop(void);

static void test_prg_load(void) {
    static const uint8_t prg[] = { 0x01, 0x08, 0x11, 0x22, 0x33 };
    static const uint8_t under_io[] = { 0x20, 0xD0, 0x44 };
    C64Program program;

    start(C64_VIDEO_PAL);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_STATE,
                          c64_machine_load_prg(machine, prg, sizeof prg, NULL, &error));
    power_on();
    run(100);
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK,
                                  c64_machine_load_prg(machine, prg, sizeof prg, &program, &error),
                                  error.message);
    TEST_ASSERT_EQUAL_HEX16(0x0801, program.address);
    TEST_ASSERT_EQUAL_UINT32(3, program.length);
    TEST_ASSERT_TRUE(program.basic);
    TEST_ASSERT_EQUAL_HEX8(0x11, c64_machine_peek(machine, 0x0801));
    TEST_ASSERT_EQUAL_HEX8(0x33, c64_machine_peek(machine, 0x0803));
    for (C64Word pointer = 0x2D; pointer <= 0x31; pointer += 2) {
        TEST_ASSERT_EQUAL_HEX8(0x04, c64_machine_peek(machine, pointer));
        TEST_ASSERT_EQUAL_HEX8(0x08, c64_machine_peek(machine, (C64Word)(pointer + 1)));
    }

    /* One byte early is BASIC too, if that byte is the zero which belongs there. */
    static const uint8_t early[] = { 0x00, 0x08, 0x00, 0x11 };
    static const uint8_t not_early[] = { 0x00, 0x08, 0x60 };
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_prg_inspect(early, sizeof early, &program, &error));
    TEST_ASSERT_TRUE(program.basic);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_prg_inspect(not_early, sizeof not_early, &program, &error));
    TEST_ASSERT_FALSE(program.basic);

    /* Not BASIC: BASIC's pointers stay, and the VIC-II register under the RAM is untouched. */
    c64_machine_poke(machine, 0xD020, 0x02);
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_OK, c64_machine_load_prg(machine, under_io, sizeof under_io, &program, &error));
    TEST_ASSERT_FALSE(program.basic);
    TEST_ASSERT_EQUAL_HEX8(0x04, c64_machine_peek(machine, 0x2D));
    TEST_ASSERT_EQUAL_HEX8(0x02, c64_machine_peek(machine, 0xD020) & 0x0F);
    c64_machine_poke(machine, 0x0000, 0x2F); /* the port's usual direction */
    c64_machine_poke(machine, 0x0001, 0x30); /* all RAM */
    TEST_ASSERT_EQUAL_HEX8(0x44, c64_machine_peek(machine, 0xD020));
    stop();
}

static void test_prg_rejects_what_does_not_fit(void) {
    static const uint8_t short_image[] = { 0x01, 0x08 };
    static const uint8_t past_end[] = { 0xFF, 0xFF, 1, 2 };
    static const uint8_t last_byte[] = { 0xFF, 0xFF, 1 };
    C64Program program = { 0 };

    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_prg_inspect(short_image, sizeof short_image, &program, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_prg_inspect(past_end, sizeof past_end, &program, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_prg_inspect(short_image, 0, &program, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_prg_inspect(NULL, 3, &program, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_prg_inspect(last_byte, sizeof last_byte, &program, &error));
    TEST_ASSERT_EQUAL_UINT32(1, program.length);

    /* A rejected image leaves memory alone. */
    start(C64_VIDEO_PAL);
    power_on();
    c64_machine_poke(machine, 0xFFFF, 0x5A);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_machine_load_prg(machine, past_end, sizeof past_end, NULL, &error));
    TEST_ASSERT_FALSE(c64_machine_basic_ready(machine));
    c64_machine_poke(machine, 0x0000, 0x2F); /* the port's usual direction */
    c64_machine_poke(machine, 0x0001, 0x30);
    TEST_ASSERT_EQUAL_HEX8(0x5A, c64_machine_peek(machine, 0xFFFF));
    c64_machine_poke(machine, 0x009D, 0x80);
    TEST_ASSERT_TRUE(c64_machine_basic_ready(machine));
    stop();
}

static void stop(void) {
    c64_machine_destroy(machine);
    machine = NULL;
}

static void test_create_rejects_bad_arguments(void) {
    const C64MachineModel bad = { (C64VideoStandard)7, C64_SID_6581 };
    C64Machine* none = (C64Machine*)&error; /* must be overwritten */

    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_machine_create(&bad, &none, &error));
    TEST_ASSERT_NULL(none);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_machine_create(NULL, &none, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_machine_create(&bad, NULL, &error));
    c64_machine_destroy(NULL);
}

static void test_power_on_needs_all_firmware(void) {
    const C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };
    static const C64Byte image[C64_BASIC_SIZE];

    stop();
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_create(&model, &machine, &error));
    load(C64_FIRMWARE_BASIC, image, sizeof image);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_MISSING_FIRMWARE, c64_machine_power_on(machine, &error));
    TEST_ASSERT_FALSE(snapshot().powered);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_STATE, c64_machine_run_cycles(machine, 1, &error));
}

static void test_firmware_loads_are_validated(void) {
    start(C64_VIDEO_PAL);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_machine_load_firmware(machine, C64_FIRMWARE_CHARGEN, basic,
                                                    sizeof basic, fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_machine_load_firmware(machine, C64_FIRMWARE_BASIC, NULL, sizeof basic,
                                                    fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_machine_load_firmware(machine, (C64FirmwareRole)4, basic,
                                                    sizeof basic, fingerprint, &error));
    power_on();
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_STATE,
                          c64_machine_load_firmware(machine, C64_FIRMWARE_BASIC, basic,
                                                    sizeof basic, fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_STATE, c64_machine_power_on(machine, &error));
}

static void test_firmware_is_copied(void) {
    start(C64_VIDEO_PAL);
    memset(basic, 0x11, sizeof basic); /* the caller's buffer changes afterwards */
    power_on();
    TEST_ASSERT_EQUAL_HEX8(BASIC_MARK, c64_machine_peek(machine, 0xA000));
}

static void test_reset_vector_comes_from_the_kernal(void) {
    start(C64_VIDEO_PAL);
    power_on();
    run(7 + 30);
    TEST_ASSERT_EQUAL_HEX16(0xE000, snapshot().pc);
    TEST_ASSERT_EQUAL_UINT64(37, snapshot().cycles);
}

static void test_the_processor_port_banks_memory(void) {
    start(C64_VIDEO_PAL);
    power_on(); /* every pin is an input: all three lines are pulled high */
    c64_machine_poke(machine, 0xA000, 0x5A); /* lands in RAM under BASIC */
    TEST_ASSERT_EQUAL_HEX8(BASIC_MARK, c64_machine_peek(machine, 0xA000));
    TEST_ASSERT_EQUAL_HEX8(KERNAL_MARK, c64_machine_peek(machine, 0xFFF0));

    c64_machine_poke(machine, 0x0000, 0x2F); /* what the KERNAL writes */
    c64_machine_poke(machine, 0x0001, 0x37);
    TEST_ASSERT_EQUAL_HEX8(0x37, c64_machine_peek(machine, 0x0001));

    c64_machine_poke(machine, 0x0001, 0x34); /* all RAM */
    TEST_ASSERT_EQUAL_HEX8(0x5A, c64_machine_peek(machine, 0xA000));
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_machine_peek(machine, 0xE003));
    c64_machine_poke(machine, 0xD000, 0x66);
    TEST_ASSERT_EQUAL_HEX8(0x66, c64_machine_peek(machine, 0xD000));

    c64_machine_poke(machine, 0x0001, 0x33); /* character ROM */
    TEST_ASSERT_EQUAL_HEX8(CHARGEN_MARK, c64_machine_peek(machine, 0xD000));
}

static void test_a_program_switches_banks(void) {
    /* LDA #$2F : STA $00 : LDA #$34 : STA $01 : LDA $A000 : STA $0400 : JMP self */
    static const C64Byte program[] = { 0xA9, 0x2F, 0x85, 0x00, 0xA9, 0x34, 0x85, 0x01, 0xAD,
                                       0x00, 0xA0, 0x8D, 0x00, 0x04, 0x4C, 0x0E, 0xC0 };

    start(C64_VIDEO_PAL);
    kernal[0] = 0x4C; /* JMP $C000 */
    kernal[1] = 0x00;
    kernal[2] = 0xC0;
    load(C64_FIRMWARE_KERNAL, kernal, sizeof kernal);
    power_on();
    for (unsigned i = 0; i < sizeof program; i++) {
        c64_machine_poke(machine, (C64Word)(0xC000 + i), program[i]);
    }
    c64_machine_poke(machine, 0xA000, 0x5A);
    run(100);
    TEST_ASSERT_EQUAL_HEX8(0x5A, c64_machine_peek(machine, 0x0400));
}

/* A write to the processor port reaches RAM too, but with nothing driving the data lines: it stores
 * the byte the VIC-II fetched in that cycle. */
static void test_a_port_write_stores_the_video_byte_in_ram(void) {
    /* LDA #$2F : STA $00 : LDA #$37 : STA $01 : JMP self */
    static const C64Byte program[] = { 0xA9, 0x2F, 0x85, 0x00, 0xA9, 0x37,
                                       0x85, 0x01, 0x4C, 0x08, 0xC0 };
    C64Byte stored[2];

    start(C64_VIDEO_PAL);
    kernal[0] = 0x4C; /* JMP $C000 */
    kernal[1] = 0x00;
    kernal[2] = 0xC0;
    load(C64_FIRMWARE_KERNAL, kernal, sizeof kernal);
    power_on();
    for (unsigned i = 0; i < sizeof program; i++) {
        c64_machine_poke(machine, (C64Word)(0xC000 + i), program[i]);
    }
    /* Whatever the chip fetches from its bank, it is this. The screen is off after power on. */
    for (unsigned address = 2; address < 0x4000; address++) {
        c64_machine_poke(machine, (C64Word)address, 0x5A);
    }
    run(100);
    c64_machine_read_memory(machine, C64_VIEW_RAM, 0x0000, stored, sizeof stored);
    TEST_ASSERT_EQUAL_HEX8(0x5A, stored[0]);
    TEST_ASSERT_EQUAL_HEX8(0x5A, stored[1]);
    TEST_ASSERT_EQUAL_HEX8(0x2F, c64_machine_peek(machine, 0x0000));
    TEST_ASSERT_EQUAL_HEX8(0x37, c64_machine_peek(machine, 0x0001));

    /* The debugger's writes are not the CPU's. */
    c64_machine_poke(machine, 0x0001, 0x35);
    c64_machine_read_memory(machine, C64_VIEW_RAM, 0x0001, stored, 1);
    TEST_ASSERT_EQUAL_HEX8(0x5A, stored[0]);
}

static void test_io_area(void) {
    start(C64_VIDEO_PAL);
    power_on();
    c64_machine_poke(machine, 0xD800, 0xAB);
    TEST_ASSERT_EQUAL_HEX8(0x0B, c64_machine_peek(machine, 0xD800) & 0x0F);
    c64_machine_poke(machine, 0xD020, 0x0E);
    TEST_ASSERT_EQUAL_HEX8(0xFE, c64_machine_peek(machine, 0xD060)); /* mirrored, bits 4-7 */
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xD02F)); /* unused */
    /* CIA 1 ports read high with no key pressed; the registers mirror every 16 bytes. */
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xDC01));
    c64_machine_poke(machine, 0xDC02, 0xFF);
    c64_machine_poke(machine, 0xDC00, 0x7F);
    TEST_ASSERT_EQUAL_HEX8(0x7F, c64_machine_peek(machine, 0xDC10));
}

/* Selects CIA 1 port A lines with select (low is selected) and returns port B. */
static unsigned scan(unsigned select) {
    c64_machine_poke(machine, 0xDC02, 0xFF);
    c64_machine_poke(machine, 0xDC03, 0x00);
    c64_machine_poke(machine, 0xDC00, (C64Byte)select);
    return c64_machine_peek(machine, 0xDC01);
}

static void test_keyboard_matrix(void) {
    start(C64_VIDEO_PAL);
    power_on();
    c64_machine_set_key(machine, C64_KEY_A, true); /* line a 1, line b 2 */
    TEST_ASSERT_EQUAL_HEX8(0xFB, scan(0xFD));
    TEST_ASSERT_EQUAL_HEX8(0xFF, scan(0xFE)); /* another column */
    TEST_ASSERT_EQUAL_HEX8(0xFB, scan(0x00)); /* all columns */

    /* Three keys at the corners of a rectangle make the fourth appear. */
    c64_machine_set_key(machine, C64_KEY_D, true); /* a 2, b 2 */
    c64_machine_set_key(machine, C64_KEY_R, true); /* a 2, b 1 */
    TEST_ASSERT_EQUAL_HEX8(0xF9, scan(0xFD));
    c64_machine_set_key(machine, C64_KEY_A, false);
    c64_machine_set_key(machine, C64_KEY_D, false);
    c64_machine_set_key(machine, C64_KEY_R, false);
    TEST_ASSERT_EQUAL_HEX8(0xFF, scan(0x00));
}

static void test_joysticks_share_the_lines(void) {
    start(C64_VIDEO_PAL);
    power_on();
    c64_machine_set_joystick(machine, 1, C64_JOY_UP | C64_JOY_FIRE);
    TEST_ASSERT_EQUAL_HEX8(0xEE, scan(0xFF));
    c64_machine_set_joystick(machine, 1, 0);
    c64_machine_set_joystick(machine, 2, C64_JOY_LEFT);
    c64_machine_poke(machine, 0xDC02, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0xFB, c64_machine_peek(machine, 0xDC00));
    c64_machine_set_joystick(machine, 3, 0x1F); /* no such port */
    TEST_ASSERT_EQUAL_HEX8(0xFB, c64_machine_peek(machine, 0xDC00));
}

/* CIA 1 interrupts through IRQ, CIA 2 and RESTORE through NMI. */
static void test_interrupt_wiring(void) {
    for (int chip = 0; chip < 3; chip++) {
        /* At $C000: CLI : JMP *.  Handlers: INC $0400+chip : JMP * */
        start(C64_VIDEO_PAL);
        kernal[0x1FFA] = 0x10; /* NMI -> $E010 */
        kernal[0x1FFB] = 0xE0;
        kernal[0x1FFE] = 0x20; /* IRQ -> $E020 */
        kernal[0x1FFF] = 0xE0;
        memcpy(kernal, (const C64Byte[]){ 0x58, 0x4C, 0x01, 0xE0 }, 4);
        memcpy(kernal + 0x10, (const C64Byte[]){ 0xEE, 0x00, 0x04, 0x4C, 0x13, 0xE0 }, 6);
        memcpy(kernal + 0x20, (const C64Byte[]){ 0xEE, 0x01, 0x04, 0x4C, 0x23, 0xE0 }, 6);
        load(C64_FIRMWARE_KERNAL, kernal, sizeof kernal);
        power_on();
        run(20);
        if (chip == 2) {
            c64_machine_set_key(machine, C64_KEY_RESTORE, true);
        } else {
            const unsigned base = chip == 0 ? 0xDC00 : 0xDD00;
            c64_machine_poke(machine, (C64Word)(base + 4), 20);
            c64_machine_poke(machine, (C64Word)(base + 5), 0);
            c64_machine_poke(machine, (C64Word)(base + 13), 0x81);
            c64_machine_poke(machine, (C64Word)(base + 14), 0x01);
        }
        run(200);
        TEST_ASSERT_EQUAL_HEX8(chip == 0 ? 0 : 1, c64_machine_peek(machine, 0x0400));
        TEST_ASSERT_EQUAL_HEX8(chip == 0 ? 1 : 0, c64_machine_peek(machine, 0x0401));
    }
}

/* A program on the machine makes a sound and the samples arrive. */
static void test_sid_is_wired_to_the_bus_and_the_ring(void) {
    static const struct {
        C64Word address;
        C64Byte value;
    } writes[] = { { 0xD400, 0x45 }, { 0xD401, 0x1D }, { 0xD405, 0x00 }, { 0xD406, 0xF0 },
                   { 0xD418, 0x0F }, { 0xD404, 0x21 }, { 0xD40F, 0x40 }, { 0xD412, 0x21 } };
    C64Audio* audio = NULL;
    int16_t samples[512];
    bool heard = false;

    start(C64_VIDEO_PAL);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_audio_create(4096, &audio, &error));
    c64_machine_set_audio(machine, audio, 48000);
    power_on();
    for (size_t i = 0; i < sizeof writes / sizeof writes[0]; i++) {
        c64_machine_poke(machine, writes[i].address, writes[i].value);
    }
    run(985248 / 100); /* 10 ms */
    TEST_ASSERT_UINT_WITHIN(1, 480, c64_audio_available(audio));
    (void)c64_audio_read(audio, samples, 479);
    for (int i = 0; i < 479; i++) {
        heard = heard || samples[i] > 1000 || samples[i] < -1000;
    }
    TEST_ASSERT_TRUE(heard);
    TEST_ASSERT_NOT_EQUAL(0, c64_machine_peek(machine, 0xD41B)); /* voice 3 is moving */

    c64_machine_set_audio(machine, NULL, 0);
    c64_audio_flush(audio);
    run(985248 / 100);
    TEST_ASSERT_EQUAL_size_t(0, c64_audio_available(audio));
    c64_audio_destroy(audio);
}

static void test_serial_bus_lines_read_back(void) {
    start(C64_VIDEO_PAL);
    power_on();
    c64_machine_poke(machine, 0xDD02, 0x3F);
    c64_machine_poke(machine, 0xDD00, 0x03);
    TEST_ASSERT_EQUAL_HEX8(0xC0, c64_machine_peek(machine, 0xDD00) & 0xC0); /* released */
    c64_machine_poke(machine, 0xDD00, 0x13);                                /* pull clock */
    TEST_ASSERT_EQUAL_HEX8(0x80, c64_machine_peek(machine, 0xDD00) & 0xC0);
    c64_machine_poke(machine, 0xDD00, 0x23); /* pull data */
    TEST_ASSERT_EQUAL_HEX8(0x40, c64_machine_peek(machine, 0xDD00) & 0xC0);
}

static void test_typed_text_goes_to_the_kernal_buffer(void) {
    static const uint8_t text[] = "ABCDEFGHIJKL";

    start(C64_VIDEO_PAL);
    TEST_ASSERT_EQUAL_size_t(0, c64_machine_type_text(machine, text, 12)); /* off */
    power_on();
    c64_machine_poke(machine, 0x00C6, 0); /* the KERNAL empties the buffer when it starts */
    TEST_ASSERT_EQUAL_size_t(10, c64_machine_type_text(machine, text, 12));
    TEST_ASSERT_EQUAL_HEX8('A', c64_machine_peek(machine, 0x0277));
    TEST_ASSERT_EQUAL_HEX8(10, c64_machine_peek(machine, 0x00C6));
    TEST_ASSERT_EQUAL_size_t(0, c64_machine_type_text(machine, text + 10, 2)); /* still full */
}

static void test_reset_keeps_memory_and_power_off_clears_it(void) {
    start(C64_VIDEO_PAL);
    power_on();
    c64_machine_poke(machine, 0x1234, 0x99);
    run(100);
    c64_machine_reset(machine);
    TEST_ASSERT_EQUAL_HEX8(0x99, c64_machine_peek(machine, 0x1234));
    c64_machine_power_off(machine);
    c64_machine_reset(machine); /* nothing when off */
    power_on();
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_machine_peek(machine, 0x1234));
    TEST_ASSERT_EQUAL_UINT64(0, snapshot().cycles);
}

/* The KERNAL tells PAL from NTSC by whether raster line 311 is ever reached. */
static void test_raster_compare_line_311_exists_only_on_pal(void) {
    for (int standard = C64_VIDEO_PAL; standard <= C64_VIDEO_NTSC; standard++) {
        const int pal = standard == C64_VIDEO_PAL;

        start((C64VideoStandard)standard);
        power_on();
        c64_machine_poke(machine, 0xD012, 0x37);
        c64_machine_poke(machine, 0xD011, 0x9B);
        run(pal ? 312 * 63 : 263 * 65); /* one frame */
        TEST_ASSERT_EQUAL(pal, c64_machine_peek(machine, 0xD019) & 0x01);
        TEST_ASSERT_EQUAL_UINT(pal ? 311 : 262, snapshot().raster_line);
        TEST_ASSERT_EQUAL_UINT32(pal ? 985248u : 1022727u, snapshot().clock_hz);
    }
}

/* What the trace hook saw, in a window of cycles. */
#define TRACE_LENGTH 20000u
static C64CycleTrace traced[TRACE_LENGTH];
static size_t traced_count;

static void record(void* context, const C64CycleTrace* trace) {
    (void)context;
    if (traced_count < TRACE_LENGTH) {
        traced[traced_count++] = *trace;
    }
}

/* A program that stores in a loop, with the display on: the video chip stops it on bad lines. */
static void test_the_trace_shows_the_video_chip_taking_the_bus(void) {
    start(C64_VIDEO_PAL);
    /* LDA #$1B / STA $D011 / loop: INC $0400 / JMP loop */
    memcpy(kernal,
           (const C64Byte[]){ 0xA9, 0x1B, 0x8D, 0x11, 0xD0, 0xEE, 0x00, 0x04, 0x4C, 0x05, 0xE0 },
           11);
    load(C64_FIRMWARE_KERNAL, kernal, sizeof kernal);
    power_on();
    run(312u * 63u);
    traced_count = 0;
    c64_machine_set_cycle_hook(machine, record, NULL);
    run(TRACE_LENGTH);
    c64_machine_set_cycle_hook(machine, NULL, NULL);
    run(10);
    TEST_ASSERT_EQUAL_size_t(TRACE_LENGTH, traced_count);

    unsigned low = 0;
    unsigned writes_while_low = 0;
    unsigned run_length = 0;
    for (size_t i = 0; i < traced_count; i++) {
        const C64CycleTrace* cycle = &traced[i];
        TEST_ASSERT_EQUAL_UINT64(312u * 63u + i, cycle->cycle);
        run_length = cycle->ba ? run_length + 1u : 0u;
        if (!cycle->ba) {
            continue;
        }
        low++;
        /* A read is never made while BA is low; writes get three more cycles. */
        TEST_ASSERT_TRUE(cycle->access != C64_BUS_READ);
        if (cycle->access == C64_BUS_WRITE) {
            writes_while_low++;
            TEST_ASSERT_TRUE(run_length <= 3);
        }
    }
    TEST_ASSERT_TRUE(low >= 43);
    TEST_ASSERT_TRUE(writes_while_low > 0);
}

static void test_ram_powers_on_in_a_fixed_pattern(void) {
    start(C64_VIDEO_PAL);
    power_on();
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_machine_peek(machine, 0x1000));
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_machine_peek(machine, 0x103F));
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0x1040));
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0x3FFF));
}

static uint32_t next_random(uint32_t* state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

/* What a program sees at $D419 and $D41A after selecting a port through CIA 1's port A. */
static void test_paddles_and_the_mouse_are_read_through_the_selected_port(void) {
    start(C64_VIDEO_PAL);
    power_on();
    run(100);
    c64_machine_poke(machine, 0xDC02, 0xFF); /* port A all outputs */

    /* Nothing attached: 255, whichever port is selected. */
    c64_machine_poke(machine, 0xDC00, 0x40);
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xD419));
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xD41A));

    c64_machine_set_paddles(machine, 1, 10, 20);
    c64_machine_set_paddles(machine, 2, 200, 100);
    c64_machine_poke(machine, 0xDC00, 0x40); /* %01: port 1 */
    TEST_ASSERT_EQUAL_HEX8(10, c64_machine_peek(machine, 0xD419));
    TEST_ASSERT_EQUAL_HEX8(20, c64_machine_peek(machine, 0xD41A));
    c64_machine_poke(machine, 0xDC00, 0x80); /* %10: port 2 */
    TEST_ASSERT_EQUAL_HEX8(200, c64_machine_peek(machine, 0xD419));
    TEST_ASSERT_EQUAL_HEX8(100, c64_machine_peek(machine, 0xD41A));
    c64_machine_poke(machine, 0xDC00, 0xFF); /* both: nothing is connected */
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xD419));
    c64_machine_poke(machine, 0xDC00, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xD41A));

    /* Another port number changes nothing. */
    c64_machine_set_paddles(machine, 3, 1, 1);
    c64_machine_set_paddles(machine, 0, 1, 1);
    c64_machine_poke(machine, 0xDC00, 0x40);
    TEST_ASSERT_EQUAL_HEX8(10, c64_machine_peek(machine, 0xD419));

    /* The mouse reports its position modulo 64 in bits 6 to 1. Right is up in X; down is down in Y,
     * which lowers the counter. */
    c64_machine_move_mouse(machine, 1, 3, -2);
    TEST_ASSERT_EQUAL_HEX8(3 << 1, c64_machine_peek(machine, 0xD419));
    TEST_ASSERT_EQUAL_HEX8(2 << 1, c64_machine_peek(machine, 0xD41A));
    c64_machine_move_mouse(machine, 1, 61, 1);
    TEST_ASSERT_EQUAL_HEX8(0, c64_machine_peek(machine, 0xD419)); /* 64 wraps to 0 */
    TEST_ASSERT_EQUAL_HEX8(1 << 1, c64_machine_peek(machine, 0xD41A));
    c64_machine_move_mouse(machine, 1, -1, 2);
    TEST_ASSERT_EQUAL_HEX8(63 << 1, c64_machine_peek(machine, 0xD419));
    TEST_ASSERT_EQUAL_HEX8(63 << 1, c64_machine_peek(machine, 0xD41A));
    /* Port 2 is untouched by it, and a reset keeps the devices but power on removes them. */
    c64_machine_poke(machine, 0xDC00, 0x80);
    TEST_ASSERT_EQUAL_HEX8(200, c64_machine_peek(machine, 0xD419));
    c64_machine_power_off(machine);
    power_on();
    c64_machine_poke(machine, 0xDC02, 0xFF);
    c64_machine_poke(machine, 0xDC00, 0x40);
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_machine_peek(machine, 0xD419));
    stop();
}

/* Random lengths and contents, and P00 headers with a few bytes damaged. A PRG that is accepted
 * must load; one that is refused must change nothing. The sanitizer builds check the bounds. */
static void test_random_prg_and_p00_images_never_reach_outside_memory(void) {
    static uint8_t image[C64_P00_HEADER_SIZE + 0x10010];
    static const uint8_t lengths[] = { 0, 1, 2, 3, 25, 26, 27, 28, 255 };
    uint32_t random = 0x9E3779B9u;
    unsigned accepted = 0;
    unsigned refused = 0;

    start(C64_VIDEO_PAL);
    power_on();
    run(100);
    for (unsigned round = 0; round < 3000; round++) {
        const size_t length = round % 3 == 0 ? lengths[next_random(&random) % sizeof lengths]
                                             : next_random(&random) % 0x10010;
        C64Program program;
        uint8_t name[16];

        for (size_t i = 0; i < length; i++) {
            image[i] = (uint8_t)(next_random(&random) >> 11);
        }
        if (round % 2 == 0 && length >= 2) {
            /* Often a load address near the end of memory, where the length matters. */
            image[0] = (uint8_t)(next_random(&random) >> 7);
            image[1] = next_random(&random) % 4 == 0 ? 0xFF : (uint8_t)(next_random(&random) >> 9);
        }
        if (c64_prg_inspect(image, length, &program, &error) == C64_RESULT_OK) {
            accepted++;
            TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                                  c64_machine_load_prg(machine, image, length, &program, &error));
            TEST_ASSERT_LESS_OR_EQUAL_UINT32(0x10000u, (uint32_t)program.address + program.length);
        } else {
            refused++;
            TEST_ASSERT_NOT_EQUAL_INT(C64_RESULT_OK,
                                      c64_machine_load_prg(machine, image, length, NULL, &error));
        }

        memcpy(image, "C64File\0", 8);
        for (unsigned change = next_random(&random) % 4; change > 0; change--) {
            image[next_random(&random) % C64_P00_HEADER_SIZE] =
                (uint8_t)(next_random(&random) >> 13);
        }
        (void)c64_p00_inspect(image, length, name, &error);
        (void)c64_p00_inspect(image, length, NULL, &error);
    }
    TEST_ASSERT_GREATER_THAN_UINT(100, accepted);
    TEST_ASSERT_GREATER_THAN_UINT(100, refused);
    stop();
}

void run_machine_tests(void) {
    RUN_TEST(test_prg_load);
    RUN_TEST(test_prg_rejects_what_does_not_fit);
    RUN_TEST(test_paddles_and_the_mouse_are_read_through_the_selected_port);
    RUN_TEST(test_random_prg_and_p00_images_never_reach_outside_memory);
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_create_rejects_bad_arguments);
    RUN_TEST(test_power_on_needs_all_firmware);
    RUN_TEST(test_firmware_loads_are_validated);
    RUN_TEST(test_firmware_is_copied);
    RUN_TEST(test_reset_vector_comes_from_the_kernal);
    RUN_TEST(test_the_processor_port_banks_memory);
    RUN_TEST(test_a_program_switches_banks);
    RUN_TEST(test_io_area);
    RUN_TEST(test_keyboard_matrix);
    RUN_TEST(test_joysticks_share_the_lines);
    RUN_TEST(test_interrupt_wiring);
    RUN_TEST(test_sid_is_wired_to_the_bus_and_the_ring);
    RUN_TEST(test_serial_bus_lines_read_back);
    RUN_TEST(test_typed_text_goes_to_the_kernal_buffer);
    RUN_TEST(test_reset_keeps_memory_and_power_off_clears_it);
    RUN_TEST(test_raster_compare_line_311_exists_only_on_pal);
    RUN_TEST(test_the_trace_shows_the_video_chip_taking_the_bus);
    RUN_TEST(test_ram_powers_on_in_a_fixed_pattern);
    RUN_TEST(test_a_port_write_stores_the_video_byte_in_ram);
    stop();
}
