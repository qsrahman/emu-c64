/* The SID on its own, and the sample ring. */
#include <string.h>

#include "audio/ring.h"
#include "audio/sid.h"
#include "suites.h"
#include "unity.h"

#define CLOCK 985248u

static C64Sid sid;
static int16_t samples[48000];

static void start(void) {
    c64_sid_init(&sid, false, CLOCK);
    for (unsigned i = 0; i < 3; i++) {
        sid.voices[i].phase = 0; /* so that the expected values are easy to work out */
    }
    c64_sid_set_sample_rate(&sid, 48000);
}

static void write(unsigned reg, unsigned value) {
    c64_sid_write(&sid, reg, (C64Byte)value);
}

static void run(unsigned cycles) {
    int16_t ignored;
    for (unsigned i = 0; i < cycles; i++) {
        (void)c64_sid_tick(&sid, &ignored);
    }
}

/* Runs until count samples have been produced. */
static void record(unsigned count) {
    unsigned taken = 0;
    while (taken < count) {
        int16_t sample;
        if (c64_sid_tick(&sid, &sample)) {
            samples[taken++] = sample;
        }
    }
}

static unsigned osc3(void) {
    return c64_sid_read(&sid, 0x1B);
}

static unsigned env3(void) {
    return c64_sid_read(&sid, 0x1C);
}

/* Voice 3 with the given waveform at a frequency whose oscillator 3 readback steps one a cycle. */
static void voice3(unsigned control, unsigned frequency) {
    write(14, frequency & 0xFF);
    write(15, frequency >> 8);
    write(18, control);
}

static void test_sawtooth_and_triangle_shapes(void) {
    start();
    voice3(0x20, 0x1000); /* the accumulator's top byte rises every 16 cycles */
    run(16 * 100);
    TEST_ASSERT_EQUAL_HEX8(100, osc3());
    start();
    voice3(0x10, 0x1000);
    run(16 * 100);
    TEST_ASSERT_EQUAL_HEX8(200, osc3()); /* twice the slope on the way up */
    run(16 * 100);
    TEST_ASSERT_EQUAL_HEX8(111, osc3()); /* and back down after half a cycle */
}

static void test_pulse_width(void) {
    unsigned high = 0;

    start();
    write(16, 0x00);
    write(17, 0x04); /* a quarter of the period low */
    voice3(0x40, 0x1000);
    for (unsigned i = 0; i < 4096; i++) {
        run(1);
        high += osc3() == 0xFF;
    }
    TEST_ASSERT_EQUAL_UINT(3072, high);
    voice3(0x48, 0x1000); /* the test bit holds it high */
    run(1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, osc3());
}

static void test_noise_changes_and_repeats_from_reset(void) {
    C64Byte first[32];
    bool varied = false;

    for (int pass = 0; pass < 2; pass++) {
        start();
        voice3(0x80, 0x8000);
        for (unsigned i = 0; i < 32; i++) {
            run(64);
            if (pass == 0) {
                first[i] = (C64Byte)osc3();
                varied = varied || first[i] != first[0];
            } else {
                TEST_ASSERT_EQUAL_HEX8(first[i], osc3());
            }
        }
    }
    TEST_ASSERT_TRUE(varied);
}

/* Noise combined with sawtooth at an accumulator of zero pulls every output bit low. Letting go of
 * the test bit shifts the register, so the cleared bits leave the outputs and come back one bit
 * higher the next time round. */
static void test_combined_noise_wears_the_register_away(void) {
    start();
    write(18, 0x88);
    TEST_ASSERT_EQUAL_HEX8(0xFE, osc3()); /* as the reset line leaves it */
    write(18, 0xA8);
    write(18, 0x80); /* to noise alone: nothing is written back first */
    run(8);
    TEST_ASSERT_EQUAL_HEX8(0xFE, osc3());
    write(18, 0xA0); /* combined: clears the bits driving the outputs */
    run(8);
    write(18, 0x80);
    run(8);
    TEST_ASSERT_EQUAL_HEX8(0x00, osc3());
}

static void test_test_bit_fills_the_noise_register_slowly(void) {
    start();
    write(18, 0xA0);
    run(8); /* wears it */
    write(18, 0x88);
    run(1000);
    TEST_ASSERT_EQUAL_HEX8(0x00, osc3());
    run(40000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, osc3());
}

static void test_sync_and_ring_use_the_previous_voice(void) {
    start();
    write(7, 0x00); /* voice 2 drives voice 3 */
    write(8, 0x80); /* its top bit rises every 512 cycles */
    voice3(0x22, 0x1000);
    run(255);
    TEST_ASSERT_EQUAL_HEX8(15, osc3());
    run(1);
    TEST_ASSERT_EQUAL_HEX8(0, osc3()); /* reset by the rising bit of voice 2 */

    start();
    write(8, 0x80);
    voice3(0x14, 0x1000);
    run(256); /* the triangle is flipped while voice 2's top bit is clear, not while it is set */
    TEST_ASSERT_EQUAL_HEX8(0x20, osc3());
}

static void test_reset_leaves_the_oscillators_where_they_were(void) {
    c64_sid_init(&sid, false, CLOCK);
    voice3(0x20, 0);
    TEST_ASSERT_EQUAL_HEX8(0x55, osc3()); /* the power-on value */
    write(15, 0x10);
    run(256);
    c64_sid_reset(&sid);
    voice3(0x20, 0);
    TEST_ASSERT_EQUAL_HEX8(0x65, osc3());
}

static void test_no_waveform_holds_the_output_until_it_drains(void) {
    start();
    voice3(0x40, 0); /* a pulse of width 0 is always high */
    write(18, 0x00);
    run(50000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, osc3());
    run(50000);
    TEST_ASSERT_EQUAL_HEX8(0, osc3());
}

static void test_envelope_attack_decay_sustain_release(void) {
    start();
    write(19, 0x00); /* fastest attack and decay */
    write(20, 0x80); /* sustain at 0x88, fastest release */
    write(18, 0x01);
    run(3 + 9 * 254); /* the gate and each step take a cycle or two to show */
    TEST_ASSERT_EQUAL_HEX8(254, env3());
    run(9);
    TEST_ASSERT_EQUAL_HEX8(255, env3());
    run(9 * (255 - 0x88));
    TEST_ASSERT_EQUAL_HEX8(0x88, env3());
    run(10000);
    TEST_ASSERT_EQUAL_HEX8(0x88, env3()); /* held while the gate is on */
    write(18, 0x00);
    run(9 * 20000);
    TEST_ASSERT_EQUAL_HEX8(0, env3());
}

static void test_release_slows_as_it_falls(void) {
    unsigned at_high = 0;
    unsigned at_low = 0;

    start();
    write(19, 0x00);
    write(20, 0xF0);
    write(18, 0x01);
    run(9 * 300);
    write(18, 0x00);
    while (env3() > 0xC0) {
        run(1);
    }
    while (env3() > 0xB0) {
        run(1);
        at_high++;
    }
    while (env3() > 0x14) {
        run(1);
    }
    while (env3() > 0x10) {
        run(1);
        at_low++;
    }
    /* Sixteen steps near the top take 16 periods; four near the bottom take 4 times 8. */
    TEST_ASSERT_UINT_WITHIN(9, 16 * 9, at_high);
    TEST_ASSERT_UINT_WITHIN(9 * 8, 4 * 8 * 9, at_low);
}

/* Shortening the rate below the running count makes the envelope wait for the count to wrap. */
static void test_envelope_delay_bug(void) {
    start();
    write(19, 0xA0); /* a slow attack: 977 cycles a step */
    write(18, 0x01);
    run(500);
    write(19, 0x00); /* now 9 cycles, but the count is already at 500 */
    run(1000);
    TEST_ASSERT_EQUAL_HEX8(0, env3());
    run(32768);
    TEST_ASSERT_TRUE(env3() > 0);
}

static unsigned rising_crossings(unsigned count) {
    unsigned crossings = 0;
    for (unsigned i = 1; i < count; i++) {
        crossings += samples[i - 1] < 0 && samples[i] >= 0;
    }
    return crossings;
}

static int peak(unsigned count) {
    int result = 0;
    for (unsigned i = 0; i < count; i++) {
        const int value = samples[i] < 0 ? -samples[i] : samples[i];
        result = value > result ? value : result;
    }
    return result;
}

/* A 440 Hz sawtooth on voice 1 at full envelope. */
static void play_a4(void) {
    start();
    write(0, 7493 & 0xFF);
    write(1, 7493 >> 8);
    write(5, 0x00);
    write(6, 0xF0);
    write(24, 0x0F);
    write(4, 0x21);
}

static void test_one_second_has_the_right_pitch_and_sample_count(void) {
    play_a4();
    unsigned produced = 0;
    for (unsigned i = 0; i < CLOCK; i++) {
        int16_t sample;
        if (c64_sid_tick(&sid, &sample)) {
            samples[produced < 48000 ? produced : 0] = sample;
            produced++;
        }
    }
    TEST_ASSERT_EQUAL_UINT(48000, produced);
    record(48000);
    TEST_ASSERT_UINT_WITHIN(2, 440, rising_crossings(48000));
    TEST_ASSERT_TRUE(peak(48000) > 3000);
}

static void test_volume_zero_and_mute_are_silent(void) {
    play_a4();
    write(24, 0x00);
    record(4800);
    record(4800); /* after the step has passed through the blocking filter */
    TEST_ASSERT_TRUE(peak(4800) < 200);
    play_a4();
    sid.muted = 1;
    record(4800);
    record(4800);
    TEST_ASSERT_TRUE(peak(4800) < 400);
}

static void test_low_pass_removes_a_high_tone(void) {
    play_a4();
    write(1, 0x80); /* about 1.9 kHz */
    record(4800);
    record(4800);
    const int open = peak(4800);
    write(21, 0x00);
    write(22, 0x00); /* cutoff at its lowest */
    write(23, 0x01); /* voice 1 through the filter */
    write(24, 0x1F);
    record(4800);
    record(4800);
    TEST_ASSERT_TRUE(peak(4800) * 3 < open);
}

static void test_write_only_registers_read_the_bus(void) {
    start();
    write(0, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x5A, c64_sid_read(&sid, 0x00));
    TEST_ASSERT_EQUAL_HEX8(0x5A, c64_sid_read(&sid, 0x20)); /* mirrored */
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_sid_read(&sid, 0x19));
}

static void test_ring_wraps_pads_and_flushes(void) {
    C64Audio* audio = NULL;
    C64Error error = { 0 };
    int16_t out[12];

    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_audio_create(6, &audio, &error));
    TEST_ASSERT_NULL(audio);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_audio_create(8, &audio, &error));
    for (int round = 0; round < 3; round++) {
        for (int i = 1; i <= 6; i++) {
            c64_audio_write(audio, (int16_t)(10 * round + i));
        }
        TEST_ASSERT_EQUAL_size_t(6, c64_audio_available(audio));
        TEST_ASSERT_EQUAL_size_t(6, c64_audio_read(audio, out, 6));
        TEST_ASSERT_EQUAL_INT16(10 * round + 1, out[0]);
        TEST_ASSERT_EQUAL_INT16(10 * round + 6, out[5]);
    }
    for (int i = 0; i < 11; i++) {
        c64_audio_write(audio, 7);
    }
    TEST_ASSERT_EQUAL_UINT64(3, c64_audio_stats(audio).overruns);
    TEST_ASSERT_EQUAL_size_t(8, c64_audio_read(audio, out, 12));
    TEST_ASSERT_EQUAL_INT16(0, out[11]); /* padded with silence */
    TEST_ASSERT_EQUAL_UINT64(1, c64_audio_stats(audio).underruns);

    c64_audio_write_silence(audio, 3);
    c64_audio_write(audio, 9);
    c64_audio_flush(audio);
    TEST_ASSERT_EQUAL_size_t(0, c64_audio_available(audio));
    c64_audio_write(audio, 5);
    TEST_ASSERT_EQUAL_size_t(1, c64_audio_read(audio, out, 4));
    TEST_ASSERT_EQUAL_INT16(5, out[0]);
    c64_audio_destroy(audio);
    c64_audio_destroy(NULL);
}

void run_sid_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_sawtooth_and_triangle_shapes);
    RUN_TEST(test_pulse_width);
    RUN_TEST(test_noise_changes_and_repeats_from_reset);
    RUN_TEST(test_combined_noise_wears_the_register_away);
    RUN_TEST(test_test_bit_fills_the_noise_register_slowly);
    RUN_TEST(test_sync_and_ring_use_the_previous_voice);
    RUN_TEST(test_reset_leaves_the_oscillators_where_they_were);
    RUN_TEST(test_no_waveform_holds_the_output_until_it_drains);
    RUN_TEST(test_envelope_attack_decay_sustain_release);
    RUN_TEST(test_release_slows_as_it_falls);
    RUN_TEST(test_envelope_delay_bug);
    RUN_TEST(test_one_second_has_the_right_pitch_and_sample_count);
    RUN_TEST(test_volume_zero_and_mute_are_silent);
    RUN_TEST(test_low_pass_removes_a_high_tone);
    RUN_TEST(test_write_only_registers_read_the_bus);
    RUN_TEST(test_ring_wraps_pads_and_flushes);
}
