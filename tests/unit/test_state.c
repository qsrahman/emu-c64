/* Save states: that loading a state continues exactly as the saved machine would have, and that
 * nothing but a good state can be loaded. */
#include <stdlib.h>
#include <string.h>

#include "core/state_io.h"
#include "machine/machine.h"
#include "suites.h"
#include "unity.h"

/* A KERNAL that keeps every chip busy: CIA timers with an interrupt, a VIC-II raster interrupt
 * with a sprite, a SID voice through the filter, and a loop writing RAM, color RAM and a register
 * the program also changes. Nothing in it is a ROM image of a real machine. */
static const uint8_t
    program[] = {
        0x78,                                                       /* SEI */
        0xA9, 0x34, 0x8D, 0x04, 0xDC, 0xA9, 0x12, 0x8D, 0x05, 0xDC, /* CIA 1 timer A latch */
        0xA9, 0x81, 0x8D, 0x0D, 0xDC, 0xA9, 0x11, 0x8D, 0x0E, 0xDC, /* its interrupt, and start */
        0xA9, 0x55, 0x8D, 0x06, 0xDD, 0xA9, 0x03, 0x8D, 0x07, 0xDD, /* CIA 2 timer B latch */
        0xA9, 0x01, 0x8D, 0x0F, 0xDD,                               /* start it */
        0xA9, 0x1B, 0x8D, 0x11, 0xD0, 0xA9, 0x01, 0x8D, 0x15, 0xD0, /* display on, sprite 0 on */
        0xA9, 0x60, 0x8D, 0x00, 0xD0, 0xA9, 0x70, 0x8D, 0x01, 0xD0, /* sprite position */
        0xA9, 0x80, 0x8D, 0x12, 0xD0, 0xA9, 0x01, 0x8D, 0x1A, 0xD0, /* raster interrupt */
        0xA9, 0x0F, 0x8D, 0x18, 0xD4, 0xA9, 0x10, 0x8D, 0x00, 0xD4, /* SID volume, frequency */
        0xA9, 0x20, 0x8D, 0x01, 0xD4, 0xA9, 0x08, 0x8D, 0x03, 0xD4,
        0xA9, 0x22, 0x8D, 0x05, 0xD4, 0xA9, 0xF5, 0x8D, 0x06, 0xD4,
        0xA9, 0x41, 0x8D, 0x04, 0xD4, 0xA9, 0xF1, 0x8D, 0x17, 0xD4, /* pulse, gate, filter */
        0xA9, 0x30, 0x8D, 0x16, 0xD4, 0x58,                         /* CLI */
        0xEE, 0x00, 0x04, 0xEE, 0x20, 0xD0, 0xEE, 0x00, 0xD8,       /* INC $0400, $D020, $D800 */
        0xA5, 0x02, 0x8D, 0x01, 0xD4, /* the IRQ count steers the SID */
        0x4C, 0x70, 0xE0,             /* JMP back to the INCs */
    };
static const uint8_t handler[] = {
    0x48,                         /* PHA */
    0xA9, 0xFF, 0x8D, 0x19, 0xD0, /* acknowledge the VIC-II */
    0xAD, 0x0D, 0xDC,             /* acknowledge CIA 1 */
    0xE6, 0x02,                   /* INC $02 */
    0x68, 0x40,                   /* PLA, RTI */
};
#define LOOP_ADDRESS 0xE070u
#define HANDLER_OFFSET 0x100u

typedef struct Rig {
    C64Machine* machine;
    C64FrameExchange* frames;
    C64Audio* audio;
} Rig;

static C64Error error;

/* rom_tag changes a ROM's fingerprint without changing what it does. */
static void rig_create(Rig* rig, C64VideoStandard standard, C64SidModel sid, uint8_t rom_tag) {
    static C64Byte basic[C64_BASIC_SIZE];
    static C64Byte kernal[C64_KERNAL_SIZE];
    static C64Byte chargen[C64_CHARGEN_SIZE];
    const C64MachineModel model = { standard, sid };
    uint8_t fingerprint[C64_SHA256_SIZE] = { 1 };

    fingerprint[1] = rom_tag;
    memset(basic, 0xB0, sizeof basic);
    memset(chargen, 0xC0, sizeof chargen);
    memset(kernal, 0xEA, sizeof kernal);
    memcpy(kernal, program, sizeof program);
    memcpy(kernal + HANDLER_OFFSET, handler, sizeof handler);
    kernal[0x1FFA] = 0x0C; /* NMI: an RTI */
    kernal[0x1FFB] = 0xE1;
    kernal[0x1FFC] = 0x00; /* reset */
    kernal[0x1FFD] = 0xE0;
    kernal[0x1FFE] = 0x00; /* IRQ */
    kernal[0x1FFF] = 0xE1;
    memset(rig, 0, sizeof *rig);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_create(&model, &rig->machine, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_frames_create(&rig->frames, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_audio_create(1u << 15, &rig->audio, &error));
    c64_machine_set_frame_exchange(rig->machine, rig->frames);
    c64_machine_set_audio(rig->machine, rig->audio, 44100);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_load_firmware(rig->machine, C64_FIRMWARE_BASIC, basic,
                                                    sizeof basic, fingerprint, &error));
    fingerprint[2] = 1;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_load_firmware(rig->machine, C64_FIRMWARE_KERNAL, kernal,
                                                    sizeof kernal, fingerprint, &error));
    fingerprint[2] = 2;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_load_firmware(rig->machine, C64_FIRMWARE_CHARGEN, chargen,
                                                    sizeof chargen, fingerprint, &error));
}

static void rig_destroy(Rig* rig) {
    c64_machine_destroy(rig->machine);
    c64_frames_destroy(rig->frames);
    c64_audio_destroy(rig->audio);
}

static void power_on(Rig* rig) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_machine_power_on(rig->machine, &error),
                                  error.message);
}

static void run(Rig* rig, uint64_t cycles) {
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(rig->machine, cycles, &error));
}

/* The state as bytes, in a buffer the caller frees. */
static uint8_t* save(const Rig* rig, size_t* length, const void* thumbnail,
                     size_t thumbnail_length) {
    const size_t size = c64_machine_state_size(rig->machine, thumbnail_length);
    uint8_t* bytes = malloc(size);

    TEST_ASSERT_GREATER_THAN_UINT(0, size);
    TEST_ASSERT_NOT_NULL(bytes);
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK,
                                  c64_machine_save_state(rig->machine, thumbnail, thumbnail_length,
                                                         bytes, size, length, &error),
                                  error.message);
    TEST_ASSERT_EQUAL_UINT(size, *length);
    return bytes;
}

/* A fingerprint of what the host receives: the sound made so far (which it then drains) and the
 * newest frame. */
static uint32_t output_hash(const Rig* rig) {
    static int16_t samples[1u << 15];
    const size_t count = c64_audio_available(rig->audio);
    C64VideoFrame frame;
    uint32_t hash;

    TEST_ASSERT_LESS_OR_EQUAL_UINT(sizeof samples / sizeof samples[0], count);
    (void)c64_audio_read(rig->audio, samples, count);
    hash = c64_crc32(samples, count * sizeof samples[0]);
    TEST_ASSERT_TRUE(c64_frames_acquire(rig->frames, &frame));
    hash ^= c64_crc32(frame.pixels, (size_t)frame.stride * frame.height) * 31u;
    c64_frames_release(rig->frames);
    return hash;
}

static void drain_audio(const Rig* rig) {
    static int16_t samples[1u << 15];

    (void)c64_audio_read(rig->audio, samples, c64_audio_available(rig->audio));
}

/* ---- the byte reader and writer ---- */

static void test_the_writer_counts_and_stops_at_its_end(void) {
    uint8_t buffer[6];
    C64StateWriter counting;
    C64StateWriter bounded;

    c64_state_writer_init(&counting, NULL, 0);
    c64_state_put_u32(&counting, 1);
    c64_state_put_u16(&counting, 2);
    c64_state_put_u64(&counting, 3);
    TEST_ASSERT_EQUAL_UINT(14, counting.size);
    TEST_ASSERT_FALSE(counting.overflow);

    c64_state_writer_init(&bounded, buffer, sizeof buffer);
    c64_state_put_u32(&bounded, 0x04030201u);
    TEST_ASSERT_EQUAL_HEX8(0x01, buffer[0]); /* little-endian */
    TEST_ASSERT_EQUAL_HEX8(0x04, buffer[3]);
    c64_state_put_u32(&bounded, 5);
    TEST_ASSERT_TRUE(bounded.overflow);
}

static void test_the_reader_refuses_what_is_not_there_or_not_valid(void) {
    static const uint8_t bytes[] = {
        2, 0x00, 0x00, 0x80, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x20, 0x44
    };
    C64StateReader reader;
    float value;

    c64_state_reader_init(&reader, bytes, sizeof bytes);
    (void)c64_state_get_bool(&reader); /* 2 is neither 0 nor 1 */
    TEST_ASSERT_TRUE(reader.error);

    c64_state_reader_init(&reader, bytes + 1, 4); /* 0x7F800000: infinity */
    (void)c64_state_get_f32(&reader, 1e30f);
    TEST_ASSERT_TRUE(reader.error);

    c64_state_reader_init(&reader, bytes + 5, 4); /* zero */
    TEST_ASSERT_EQUAL_FLOAT(0.0f, c64_state_get_f32(&reader, 1.0f));
    TEST_ASSERT_TRUE(c64_state_reader_done(&reader));

    c64_state_reader_init(&reader, bytes + 7, 4); /* 0x44200000 = 640 */
    value = c64_state_get_f32(&reader, 1000.0f);
    TEST_ASSERT_EQUAL_FLOAT(640.0f, value);
    c64_state_reader_init(&reader, bytes + 7, 4);
    (void)c64_state_get_f32(&reader, 100.0f); /* above the limit */
    TEST_ASSERT_TRUE(reader.error);

    c64_state_reader_init(&reader, bytes, 3);
    (void)c64_state_get_u32(&reader); /* only three bytes */
    TEST_ASSERT_TRUE(reader.error);
    c64_state_reader_init(&reader, bytes, 2);
    (void)c64_state_get_u8(&reader);
    TEST_ASSERT_FALSE(c64_state_reader_done(&reader)); /* a byte is left over */
}

static void test_the_checksum_is_the_standard_crc32(void) {
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, c64_crc32("123456789", 9));
    TEST_ASSERT_EQUAL_HEX32(0u, c64_crc32("", 0));
}

/* ---- the same machine ---- */

/* Saves at `at`, runs on, and compares with a different machine that loads the state and runs
 * the same. */
static void check_continues(C64VideoStandard standard, C64SidModel sid, uint64_t at, uint64_t then,
                            bool compare_output) {
    Rig a;
    Rig b;
    size_t saved_length;
    size_t a_length;
    size_t b_length;
    uint8_t* saved;
    uint8_t* a_end;
    uint8_t* b_end;
    uint32_t a_output = 0;
    uint32_t b_output = 0;
    C64MachineSnapshot a_snapshot;
    C64MachineSnapshot b_snapshot;

    rig_create(&a, standard, sid, 0);
    power_on(&a);
    run(&a, at);
    drain_audio(&a);
    saved = save(&a, &saved_length, NULL, 0);
    run(&a, then);
    if (compare_output) {
        a_output = output_hash(&a);
    }
    a_end = save(&a, &a_length, NULL, 0);

    rig_create(&b, standard, sid, 0); /* never powered on: the load does it */
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK,
                                  c64_machine_load_state(b.machine, saved, saved_length, &error),
                                  error.message);
    run(&b, then);
    if (compare_output) {
        b_output = output_hash(&b);
    }
    b_end = save(&b, &b_length, NULL, 0);

    c64_machine_get_snapshot(a.machine, &a_snapshot);
    c64_machine_get_snapshot(b.machine, &b_snapshot);
    TEST_ASSERT_EQUAL_UINT64(a_snapshot.cycles, b_snapshot.cycles);
    TEST_ASSERT_EQUAL_UINT(a_length, b_length);
    TEST_ASSERT_EQUAL_MEMORY(a_end, b_end, a_length);
    TEST_ASSERT_EQUAL_UINT32(a_output, b_output);
    free(saved);
    free(a_end);
    free(b_end);
    rig_destroy(&a);
    rig_destroy(&b);
}

static void test_a_loaded_state_continues_exactly(void) {
    static const uint64_t points[] = { 0, 1, 37, 5000, 19656 + 777, 60001 };

    for (unsigned i = 0; i < sizeof points / sizeof points[0]; i++) {
        check_continues(C64_VIDEO_PAL, C64_SID_6581, points[i], 80000, true);
        check_continues(C64_VIDEO_NTSC, C64_SID_8580, points[i], 80000, true);
    }
}

/* Every cycle of a short stretch, so that all phases of the CPU's instructions, the interrupt
 * sequences and the VIC-II's line are saved in the middle. */
static void test_every_cycle_can_be_saved(void) {
    for (uint64_t at = 0; at < 260; at++) {
        check_continues(C64_VIDEO_PAL, C64_SID_6581, 30000 + at, 700, false);
    }
}

static void test_a_state_is_the_same_each_time(void) {
    Rig rig;
    size_t first_length;
    size_t second_length;
    uint8_t* first;
    uint8_t* second;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 12345);
    first = save(&rig, &first_length, NULL, 0);
    second = save(&rig, &second_length, NULL, 0);
    TEST_ASSERT_EQUAL_UINT(first_length, second_length);
    TEST_ASSERT_EQUAL_MEMORY(first, second, first_length);
    free(first);
    free(second);
    rig_destroy(&rig);
}

/* ---- describing and sizing ---- */

static void test_inspect_describes_a_state(void) {
    static const uint8_t thumbnail[] = { 0x89, 'P', 'N', 'G', 1, 2, 3 };
    Rig rig;
    size_t length;
    uint8_t* bytes;
    C64StateInfo info;

    rig_create(&rig, C64_VIDEO_NTSC, C64_SID_8580, 0);
    power_on(&rig);
    run(&rig, 4321);
    bytes = save(&rig, &length, thumbnail, sizeof thumbnail);
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_state_inspect(bytes, length, &info, &error),
                                  error.message);
    TEST_ASSERT_EQUAL_UINT16(C64_STATE_FORMAT_VERSION, info.format_version);
    TEST_ASSERT_EQUAL_INT(C64_VIDEO_NTSC, info.model.video_standard);
    TEST_ASSERT_EQUAL_INT(C64_SID_8580, info.model.sid_model);
    TEST_ASSERT_EQUAL_UINT64(4321, info.cycles);
    TEST_ASSERT_EQUAL_UINT8(1, info.fingerprints[C64_FIRMWARE_BASIC][0]);
    TEST_ASSERT_EQUAL_UINT8(2, info.fingerprints[C64_FIRMWARE_CHARGEN][2]);
    TEST_ASSERT_EQUAL_UINT(sizeof thumbnail, info.thumbnail_length);
    TEST_ASSERT_EQUAL_MEMORY(thumbnail, info.thumbnail, sizeof thumbnail);

    free(bytes);
    bytes = save(&rig, &length, NULL, 0);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_state_inspect(bytes, length, &info, &error));
    TEST_ASSERT_NULL(info.thumbnail);
    free(bytes);
    rig_destroy(&rig);
}

static void test_save_checks_its_arguments(void) {
    Rig rig;
    uint8_t buffer[16];
    size_t written = 0;
    size_t size;
    uint8_t* big;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    TEST_ASSERT_EQUAL_UINT(0, c64_machine_state_size(rig.machine, 0));
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_INVALID_STATE,
        c64_machine_save_state(rig.machine, NULL, 0, buffer, sizeof buffer, &written, &error));
    power_on(&rig);
    run(&rig, 50);
    size = c64_machine_state_size(rig.machine, 0);
    TEST_ASSERT_GREATER_THAN_UINT(65536u, size);
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_INVALID_ARGUMENT,
        c64_machine_save_state(rig.machine, NULL, 0, buffer, sizeof buffer, &written, &error));
    big = malloc(size);
    TEST_ASSERT_NOT_NULL(big);
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_INVALID_ARGUMENT,
        c64_machine_save_state(rig.machine, NULL, 0, big, size - 1, &written, &error));
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_INVALID_ARGUMENT,
        c64_machine_save_state(rig.machine, NULL, 5, big, size, &written, &error));
    TEST_ASSERT_EQUAL_UINT(0, c64_machine_state_size(rig.machine, C64_STATE_MAX_THUMBNAIL + 1));
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_OK, c64_machine_save_state(rig.machine, NULL, 0, big, size, &written, &error));
    TEST_ASSERT_EQUAL_UINT(size, written);
    free(big);
    rig_destroy(&rig);
}

/* ---- what is refused ---- */

static void test_another_machine_or_rom_is_refused(void) {
    Rig source;
    Rig other;
    size_t length;
    size_t after_length;
    uint8_t* bytes;
    uint8_t* before;
    uint8_t* after;

    rig_create(&source, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&source);
    run(&source, 3000);
    bytes = save(&source, &length, NULL, 0);

    rig_create(&other, C64_VIDEO_NTSC, C64_SID_6581, 0);
    power_on(&other);
    run(&other, 500);
    before = save(&other, &after_length, NULL, 0);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INCOMPATIBLE,
                          c64_machine_load_state(other.machine, bytes, length, &error));
    TEST_ASSERT_NOT_NULL(strstr(error.message, "PAL"));
    rig_destroy(&other);

    rig_create(&other, C64_VIDEO_PAL, C64_SID_8580, 0);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INCOMPATIBLE,
                          c64_machine_load_state(other.machine, bytes, length, &error));
    rig_destroy(&other);

    rig_create(&other, C64_VIDEO_PAL, C64_SID_6581, 9); /* a different KERNAL */
    power_on(&other);
    run(&other, 500);
    free(before);
    before = save(&other, &after_length, NULL, 0);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INCOMPATIBLE,
                          c64_machine_load_state(other.machine, bytes, length, &error));
    TEST_ASSERT_NOT_NULL(strstr(error.message, "ROM"));
    after = save(&other, &length, NULL, 0);
    TEST_ASSERT_EQUAL_UINT(after_length, length);
    TEST_ASSERT_EQUAL_MEMORY(before, after, length);
    free(after);
    rig_destroy(&other);

    /* No ROMs at all. */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_create(&(C64MachineModel){ C64_VIDEO_PAL, C64_SID_6581 },
                                             &other.machine, &error));
    other.frames = NULL;
    other.audio = NULL;
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_MISSING_FIRMWARE,
        c64_machine_load_state(other.machine, bytes, 1000000 > length ? length : length, &error));
    c64_machine_destroy(other.machine);

    free(before);
    free(bytes);
    rig_destroy(&source);
}

/* Recomputes a section's checksum after the test has changed its contents. */
static void fix_section_crc(uint8_t* bytes, size_t length, size_t header_at) {
    C64StateReader reader;
    uint32_t section_length;
    uint32_t crc;
    uint8_t out[4];

    c64_state_reader_init(&reader, bytes + header_at + 8, 4);
    section_length = c64_state_get_u32(&reader);
    TEST_ASSERT_LESS_OR_EQUAL_UINT(length, header_at + 16u + section_length);
    crc = c64_crc32(bytes + header_at + 16, section_length);
    out[0] = (uint8_t)crc;
    out[1] = (uint8_t)(crc >> 8);
    out[2] = (uint8_t)(crc >> 16);
    out[3] = (uint8_t)(crc >> 24);
    memcpy(bytes + header_at + 12, out, sizeof out);
}

/* Where section `id` (four characters) starts, header included; the format is documented. */
static size_t find_section(const uint8_t* bytes, size_t length, const char id[4]) {
    size_t position = 24;

    while (position + 16 <= length) {
        const size_t payload = (size_t)bytes[position + 8] | ((size_t)bytes[position + 9] << 8) |
                               ((size_t)bytes[position + 10] << 16);

        if (memcmp(bytes + position, id, 4) == 0) {
            return position;
        }
        position += 16 + payload;
    }
    TEST_FAIL_MESSAGE("section not found");
    return 0;
}

static void test_damage_is_found_and_changes_nothing(void) {
    Rig rig;
    size_t length;
    size_t check_length;
    uint8_t* bytes;
    uint8_t* before;
    uint8_t* after;
    unsigned tried = 0;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 30000);
    bytes = save(&rig, &length, NULL, 0);
    before = save(&rig, &check_length, NULL, 0);

    /* Every byte of the headers and of the small sections, and a spread of the rest. */
    for (size_t i = 0; i < length; i += (i < 4000 || length - i < 200) ? 1 : 211) {
        for (unsigned bit = 0; bit < 8; bit += 7) { /* the lowest and the highest bit */
            bytes[i] ^= (uint8_t)(1u << bit);
            TEST_ASSERT_NOT_EQUAL_INT_MESSAGE(
                C64_RESULT_OK, c64_machine_load_state(rig.machine, bytes, length, &error),
                "a changed byte was accepted");
            bytes[i] ^= (uint8_t)(1u << bit);
            tried++;
        }
    }
    /* Cut short at many lengths, and with a byte too many. */
    for (size_t cut = 0; cut < length; cut += (cut < 100 || length - cut < 100) ? 1 : 997) {
        TEST_ASSERT_NOT_EQUAL_INT(C64_RESULT_OK,
                                  c64_machine_load_state(rig.machine, bytes, cut, &error));
        tried++;
    }
    {
        uint8_t* longer = malloc(length + 1);

        TEST_ASSERT_NOT_NULL(longer);
        memcpy(longer, bytes, length);
        longer[length] = 0;
        TEST_ASSERT_EQUAL_INT(C64_RESULT_CORRUPT_DATA,
                              c64_machine_load_state(rig.machine, longer, length + 1, &error));
        free(longer);
    }
    TEST_ASSERT_GREATER_THAN_UINT(1000, tried);
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_UNSUPPORTED_FORMAT,
        c64_machine_load_state(rig.machine, "EMUC64XX0000000000000000", 24, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_machine_load_state(rig.machine, "", 0, &error));

    after = save(&rig, &check_length, NULL, 0);
    TEST_ASSERT_EQUAL_MEMORY(before, after, length);
    free(bytes);
    free(before);
    free(after);
    rig_destroy(&rig);
}

/* A section whose checksum is right but whose contents no chip could have: it must be refused as
 * a whole, with every other section untouched. */
static void test_impossible_contents_are_refused(void) {
    static const struct {
        const char* section;
        size_t offset;
        uint8_t value;
    } cases[] = {
        { "CPU ", 20, 99 },   /* a step the CPU never reaches */
        { "CPU ", 6, 0x00 },  /* a status register without the unused bit */
        { "CPU ", 22, 7 },    /* a flag that is neither 0 nor 1 */
        { "CRAM", 5, 0x80 },  /* color RAM is four bits */
        { "VIC ", 5, 0xFF },  /* a raster line far past the last */
        { "VIC ", 76, 2 },    /* a flag that is neither 0 nor 1 */
        { "SID ", 7, 0xFF },  /* a noise register wider than its 23 bits */
        { "CIA1", 59, 0xFF }, /* 255 serial shifts pending */
    };
    Rig rig;
    Rig control;
    size_t length;
    size_t check_length;
    uint8_t* good;
    uint8_t* bad;
    uint8_t* before;
    uint8_t* after;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 30000);
    good = save(&rig, &length, NULL, 0);
    bad = malloc(length);
    TEST_ASSERT_NOT_NULL(bad);
    before = save(&rig, &check_length, NULL, 0);

    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const size_t at = find_section(good, length, cases[i].section);
        char message[48];

        memcpy(bad, good, length);
        bad[at + 16 + cases[i].offset] = cases[i].value;
        fix_section_crc(bad, length, at);
        (void)snprintf(message, sizeof message, "case %u (%s)", i, cases[i].section);
        TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_CORRUPT_DATA,
                                      c64_machine_load_state(rig.machine, bad, length, &error),
                                      message);
    }

    /* The machine is as it was, and keeps running exactly like one that was never asked. */
    after = save(&rig, &check_length, NULL, 0);
    TEST_ASSERT_EQUAL_MEMORY(before, after, length);
    rig_create(&control, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&control);
    run(&control, 30000);
    run(&rig, 5000);
    run(&control, 5000);
    free(after);
    after = save(&rig, &check_length, NULL, 0);
    free(before);
    before = save(&control, &check_length, NULL, 0);
    TEST_ASSERT_EQUAL_MEMORY(before, after, length);

    free(good);
    free(bad);
    free(before);
    free(after);
    rig_destroy(&rig);
    rig_destroy(&control);
}

/* Damage that keeps every checksum right, as a state from a buggy or hostile writer would: the
 * range checks are all that stand between such a state and an out-of-bounds access. Whatever is
 * accepted must run, and must save to a state that loads again. The sanitizer builds are what
 * catch a bad access; C64_FUZZ_ITERATIONS raises the count for a long run. */
static void test_mutated_states_are_refused_or_run_safely(void) {
    static const char* const sections[] = {
        "CPU ", "PORT", "CRAM", "VIC ", "CIA1", "CIA2", "SID "
    };
    static const uint8_t favorites[] = { 0x00, 0x01, 0x7F, 0x80, 0xFF };
    const char* env = getenv("C64_FUZZ_ITERATIONS");
    const unsigned iterations = env != NULL ? (unsigned)strtoul(env, NULL, 10) : 600;
    uint32_t random = 0x2545F491u;
    unsigned accepted = 0;
    unsigned refused = 0;
    Rig rig;
    size_t length;
    size_t again_length;
    uint8_t* good;
    uint8_t* bad;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 40000);
    good = save(&rig, &length, NULL, 0);
    bad = malloc(length);
    TEST_ASSERT_NOT_NULL(bad);

    for (unsigned i = 0; i < iterations; i++) {
#define NEXT() (random ^= random << 13, random ^= random >> 17, random ^= random << 5, random)
        const size_t at = find_section(good, length, sections[NEXT() % 7]);
        const size_t payload = (size_t)good[at + 8] | ((size_t)good[at + 9] << 8);

        memcpy(bad, good, length);
        for (unsigned change = NEXT() % 4 + 1; change > 0; change--) {
            const size_t where = at + 16 + NEXT() % payload;

            bad[where] =
                NEXT() % 2 == 0 ? favorites[NEXT() % sizeof favorites] : (uint8_t)(NEXT() >> 8);
        }
        fix_section_crc(bad, length, at);
        if (c64_machine_load_state(rig.machine, bad, length, &error) == C64_RESULT_OK) {
            uint8_t* again;

            accepted++;
            run(&rig, 20000);
            again = save(&rig, &again_length, NULL, 0);
            {
                char message[160];
                const C64Result reload =
                    c64_machine_load_state(rig.machine, again, again_length, &error);

                (void)snprintf(message, sizeof message,
                               "round %u, section %.4s: a state the core wrote could not be "
                               "loaded: %s",
                               i, good + at, error.message);
                TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, reload, message);
            }
            free(again);
        } else {
            refused++;
        }
    }
    TEST_ASSERT_GREATER_THAN_UINT(0, accepted);
    TEST_ASSERT_GREATER_THAN_UINT(0, refused);
    free(good);
    free(bad);
    rig_destroy(&rig);
}

/* Version 1 of the CIA sections ended seventeen bytes earlier, and of the VIC-II section 26. A state
 * saved then must still load. (The CPU section is not here: it changed with the CPU library, and
 * older versions of it are refused.) */
static void test_version_1_chip_sections_still_load(void) {
    enum {
        HEADER = 24,
        SECTION = 16,
        CIA_ADDED = 17,
        VIC_ADDED = 26,
        SID_ADDED = 27 + 27 /* versions 2 and 3 */
    };
    Rig rig;
    size_t length;
    size_t old_length = HEADER;
    uint8_t* good;
    uint8_t* old;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 30000);
    good = save(&rig, &length, NULL, 0);
    old = malloc(length);
    TEST_ASSERT_NOT_NULL(old);
    memcpy(old, good, HEADER);
    for (size_t at = HEADER; at < length;) {
        uint32_t payload;
        uint32_t kept;

        memcpy(&payload, good + at + 8, 4); /* the test machine is little-endian */
        kept = payload;
        memcpy(old + old_length, good + at, SECTION + payload);
        const bool cia = memcmp(good + at, "CIA", 3) == 0;
        const bool sound = memcmp(good + at, "SID ", 4) == 0;
        if (cia || sound || memcmp(good + at, "VIC ", 4) == 0) {
            kept -= cia ? CIA_ADDED : sound ? SID_ADDED : VIC_ADDED;
            old[old_length + 4] = 1; /* version */
            memcpy(old + old_length + 8, &kept, 4);
            fix_section_crc(old, old_length + SECTION + kept, old_length);
        }
        old_length += SECTION + kept;
        at += SECTION + payload;
    }
    {
        const uint32_t total = (uint32_t)old_length;
        uint32_t header_crc;

        memcpy(old + 16, &total, 4);
        header_crc = c64_crc32(old, 20);
        memcpy(old + 20, &header_crc, 4);
    }
    TEST_ASSERT_EQUAL_UINT(length - 2 * CIA_ADDED - VIC_ADDED - SID_ADDED, old_length);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK, c64_machine_load_state(rig.machine, old, old_length, &error), error.message);
    free(good);
    free(old);
    rig_destroy(&rig);
}

/* The CPU section of an emu-c64 that had its own CPU library is version 2 or older; the layout is
 * not the same, and no state of it exists to convert, so it is refused whole. */
static void test_a_cpu_section_of_an_older_version_is_refused(void) {
    Rig rig;
    size_t length;
    size_t check_length;
    uint8_t* good;
    uint8_t* old;
    uint8_t* after;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 30000);
    good = save(&rig, &length, NULL, 0);
    old = malloc(length);
    TEST_ASSERT_NOT_NULL(old);
    memcpy(old, good, length);
    old[find_section(old, length, "CPU ") + 4] = 2; /* its version */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_machine_load_state(rig.machine, old, length, &error));
    after = save(&rig, &check_length, NULL, 0);
    TEST_ASSERT_EQUAL_MEMORY(good, after, length); /* the machine is as it was */
    free(good);
    free(old);
    free(after);
    rig_destroy(&rig);
}

static void test_an_unknown_optional_section_is_skipped_and_a_required_one_refused(void) {
    Rig rig;
    size_t length;
    uint8_t* good;
    uint8_t* extended;
    C64StateReader unused;

    rig_create(&rig, C64_VIDEO_PAL, C64_SID_6581, 0);
    power_on(&rig);
    run(&rig, 1000);
    good = save(&rig, &length, NULL, 0);
    c64_state_reader_init(&unused, good, length);

    for (unsigned required = 0; required < 2; required++) {
        const size_t extra = 16 + 3;
        uint8_t* section;

        extended = malloc(length + extra);
        TEST_ASSERT_NOT_NULL(extended);
        memcpy(extended, good, length);
        section = extended + length;
        memcpy(section, "FUTR", 4);
        section[4] = 7; /* version */
        section[5] = 0;
        section[6] = (uint8_t)required;
        section[7] = 0;
        section[8] = 3; /* length */
        memset(section + 9, 0, 3);
        section[16] = 1;
        section[17] = 2;
        section[18] = 3;
        {
            const uint32_t crc = c64_crc32(section + 16, 3);

            memcpy(section + 12, &crc, 4); /* the test machine is little-endian */
        }
        {
            /* Header: one more section, a new total, and a new header CRC. */
            const uint32_t count = 10u;
            const uint32_t total = (uint32_t)(length + extra);
            uint32_t header_crc;

            memcpy(extended + 12, &count, 4);
            memcpy(extended + 16, &total, 4);
            header_crc = c64_crc32(extended, 20);
            memcpy(extended + 20, &header_crc, 4);
        }
        TEST_ASSERT_EQUAL_INT_MESSAGE(
            required ? C64_RESULT_UNSUPPORTED_FORMAT : C64_RESULT_OK,
            c64_machine_load_state(rig.machine, extended, length + extra, &error), error.message);
        free(extended);
    }
    free(good);
    rig_destroy(&rig);
}

void run_state_tests(void) {
    RUN_TEST(test_the_writer_counts_and_stops_at_its_end);
    RUN_TEST(test_the_reader_refuses_what_is_not_there_or_not_valid);
    RUN_TEST(test_the_checksum_is_the_standard_crc32);
    RUN_TEST(test_a_loaded_state_continues_exactly);
    RUN_TEST(test_every_cycle_can_be_saved);
    RUN_TEST(test_a_state_is_the_same_each_time);
    RUN_TEST(test_inspect_describes_a_state);
    RUN_TEST(test_save_checks_its_arguments);
    RUN_TEST(test_another_machine_or_rom_is_refused);
    RUN_TEST(test_damage_is_found_and_changes_nothing);
    RUN_TEST(test_impossible_contents_are_refused);
    RUN_TEST(test_mutated_states_are_refused_or_run_safely);
    RUN_TEST(test_version_1_chip_sections_still_load);
    RUN_TEST(test_a_cpu_section_of_an_older_version_is_refused);
    RUN_TEST(test_an_unknown_optional_section_is_skipped_and_a_required_one_refused);
}
