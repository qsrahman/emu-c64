/* Exhaustive NMOS decimal-mode ADC and SBC. The model is Bruce Clark's "Decimal Mode",
 * Appendix A (http://www.6502.org/tutorials/decimal_mode.html). */
#include <stdio.h>

#include "cpu_harness.h"
#include "suites.h"
#include "unity.h"

#define ADC_IMMEDIATE 0x69u
#define SBC_IMMEDIATE 0xE9u
#define NVZC (C64_FLAG_N | C64_FLAG_V | C64_FLAG_Z | C64_FLAG_C)

/* Runs one immediate-mode instruction and returns the registers after it. */
static C64CpuState run(unsigned opcode, unsigned a, unsigned m, unsigned p) {
    const C64CpuState before = { PROGRAM, (C64Byte)a, 0, 0, 0xFD, (C64Byte)p };

    poke(PROGRAM, opcode);
    poke(PROGRAM + 1, m);
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(2, step()); /* NMOS has no decimal-mode cycle penalty */
    return regs();
}

static const char* label(unsigned a, unsigned m, unsigned carry) {
    static char text[32];
    (void)snprintf(text, sizeof text, "a=%02X m=%02X c=%u", a, m, carry);
    return text;
}

static unsigned to_bcd(int value) {
    return (unsigned)(((value / 10) << 4) | (value % 10));
}

/* Every valid BCD pair and carry: A and C are ordinary decimal arithmetic. */
static void test_every_valid_bcd_pair(void) {
    harness_start(PLAIN_6502);
    for (int i = 0; i < 2 * 100 * 100; i++) {
        const int x = i % 100;
        const int y = (i / 100) % 100;
        const int carry = i / 10000;
        const unsigned p = C64_FLAG_D | (carry ? C64_FLAG_C : 0u);
        const int sum = x + y + carry;
        const int difference = x - y - (1 - carry);
        C64CpuState after = run(ADC_IMMEDIATE, to_bcd(x), to_bcd(y), p);

        TEST_ASSERT_EQUAL_HEX8_MESSAGE(to_bcd(sum % 100), after.a,
                                       label(to_bcd(x), to_bcd(y), (unsigned)carry));
        TEST_ASSERT_EQUAL(sum > 99, (after.p & C64_FLAG_C) != 0);

        after = run(SBC_IMMEDIATE, to_bcd(x), to_bcd(y), p);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(to_bcd((difference + 100) % 100), after.a,
                                       label(to_bcd(x), to_bcd(y), (unsigned)carry));
        TEST_ASSERT_EQUAL(difference >= 0, (after.p & C64_FLAG_C) != 0);
    }
}

/* All inputs, including invalid BCD: ADC's Z and all of SBC's flags are those of the same
 * operation in binary mode. */
static void test_flags_taken_from_the_binary_operation(void) {
    harness_start(PLAIN_6502);
    for (unsigned i = 0; i < 2u * 256u * 256u; i++) {
        const unsigned a = i & 0xFFu;
        const unsigned m = (i >> 8) & 0xFFu;
        const unsigned carry = i >> 16;
        const unsigned p = carry ? C64_FLAG_C : 0u;

        TEST_ASSERT_EQUAL_HEX8_MESSAGE(run(ADC_IMMEDIATE, a, m, p).p & C64_FLAG_Z,
                                       run(ADC_IMMEDIATE, a, m, p | C64_FLAG_D).p & C64_FLAG_Z,
                                       label(a, m, carry));
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(run(SBC_IMMEDIATE, a, m, p).p & NVZC,
                                       run(SBC_IMMEDIATE, a, m, p | C64_FLAG_D).p & NVZC,
                                       label(a, m, carry));
    }
}

/* Signed value of a byte's high digit, for Clark's N and V sequence. */
static int signed_high(unsigned value) {
    const int high = (int)(value & 0xF0u);
    return high < 128 ? high : high - 256;
}

/* All inputs, including invalid BCD: A, C and ADC's N and V. */
static void test_every_input_follows_appendix_a(void) {
    harness_start(PLAIN_6502);
    for (unsigned i = 0; i < 2u * 256u * 256u; i++) {
        const unsigned a = i & 0xFFu;
        const unsigned m = (i >> 8) & 0xFFu;
        const int carry = (int)(i >> 16);
        const unsigned p = C64_FLAG_D | (carry ? C64_FLAG_C : 0u);
        int low = (int)((a & 0x0Fu) + (m & 0x0Fu)) + carry;
        int sum;
        int signed_sum;
        unsigned nv;
        C64CpuState after;

        if (low >= 0x0A) {
            low = ((low + 6) & 0x0F) + 0x10;
        }
        sum = (int)((a & 0xF0u) + (m & 0xF0u)) + low;
        if (sum >= 0xA0) {
            sum += 0x60;
        }
        signed_sum = signed_high(a) + signed_high(m) + low;
        nv = (((unsigned)signed_sum & 0x80u) != 0 ? C64_FLAG_N : 0u) |
             (signed_sum < -128 || signed_sum > 127 ? C64_FLAG_V : 0u);

        after = run(ADC_IMMEDIATE, a, m, p);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(sum & 0xFF, after.a, label(a, m, (unsigned)carry));
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(nv, after.p & (C64_FLAG_N | C64_FLAG_V),
                                       label(a, m, (unsigned)carry));
        TEST_ASSERT_EQUAL(sum >= 0x100, (after.p & C64_FLAG_C) != 0);

        low = (int)(a & 0x0Fu) - (int)(m & 0x0Fu) + carry - 1;
        if (low < 0) {
            low = ((low - 6 + 32) % 16) - 16;
        }
        sum = (int)(a & 0xF0u) - (int)(m & 0xF0u) + low;
        if (sum < 0) {
            sum -= 0x60;
        }
        TEST_ASSERT_EQUAL_HEX8_MESSAGE((sum + 512) % 256, run(SBC_IMMEDIATE, a, m, p).a,
                                       label(a, m, (unsigned)carry));
    }
}

static void test_compare_ignores_decimal_mode(void) {
    harness_start(PLAIN_6502);
    /* CMP #$0A with A = $10: binary $10 - $0A = $06. */
    TEST_ASSERT_EQUAL_HEX8(C64_FLAG_C, run(0xC9, 0x10, 0x0A, C64_FLAG_D).p & NVZC);
}

void run_cpu_decimal_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_every_valid_bcd_pair);
    RUN_TEST(test_flags_taken_from_the_binary_operation);
    RUN_TEST(test_every_input_follows_appendix_a);
    RUN_TEST(test_compare_ignores_decimal_mode);
    harness_stop();
}
