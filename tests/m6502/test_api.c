/* The public interface of the standalone CPU: creation, pins, reset and the trace without peek. */
#include <stdio.h>

#include "harness.h"
#include "suites.h"
#include "unity.h"

static uint8_t no_read(void* context, uint16_t address) {
    (void)context;
    (void)address;
    return 0xEA;
}

static void no_write(void* context, uint16_t address, uint8_t value) {
    (void)context;
    (void)address;
    (void)value;
}

static void test_create_needs_a_complete_bus(void) {
    const M6502Bus no_reader = { NULL, no_write, NULL, NULL };
    const M6502Bus no_writer = { no_read, NULL, NULL, NULL };

    TEST_ASSERT_NULL(m6502_create(NULL));
    TEST_ASSERT_NULL(m6502_create(&no_reader));
    TEST_ASSERT_NULL(m6502_create(&no_writer));
    m6502_destroy(NULL);
}

/* A bus that returns NOP for everything and ignores writes is enough to run the CPU. */
static void test_runs_on_a_trivial_bus(void) {
    const M6502Bus bus = { no_read, no_write, NULL, NULL };
    M6502* nops = m6502_create(&bus);
    M6502State state;

    TEST_ASSERT_NOT_NULL(nops);
    TEST_ASSERT_EQUAL_UINT(7, m6502_step(nops)); /* reset: PC is the vector, $EAEA */
    m6502_get_state(nops, &state);
    TEST_ASSERT_EQUAL_HEX16(0xEAEA, state.pc);
    TEST_ASSERT_EQUAL_UINT(2, m6502_step(nops));
    TEST_ASSERT_EQUAL_UINT64(9, m6502_cycles(nops));
    m6502_destroy(nops);
}

static void test_trace_without_peek_shows_registers_only(void) {
    const M6502Bus bus = { no_read, no_write, NULL, NULL };
    M6502* nops = m6502_create(&bus);
    char line[96];

    TEST_ASSERT_NOT_NULL(nops);
    (void)m6502_step(nops);
    m6502_trace(nops, line, sizeof line);
    TEST_ASSERT_EQUAL_STRING("EAEA                         A:00 X:00 Y:00 SP:FD P:24 CYC:7", line);
    m6502_destroy(nops);
}

/* The SO pin sets V, which only software clears; a branch on V sees it at once. */
static void test_overflow_pin_sets_v_for_the_next_instruction(void) {
    static const uint8_t code[] = { 0x70, 0x02, 0xEA, 0xEA, 0xB8 }; /* BVS +2, NOP, NOP, CLV */

    harness_start();
    load_program(PROGRAM, code, sizeof code);
    TEST_ASSERT_EQUAL_HEX8(0, regs().p & M6502_FLAG_V);
    m6502_set_overflow(cpu);
    TEST_ASSERT_EQUAL_HEX8(M6502_FLAG_V, regs().p & M6502_FLAG_V);
    (void)step(); /* taken */
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 4, regs().pc);
    (void)step(); /* CLV */
    TEST_ASSERT_EQUAL_HEX8(0, regs().p & M6502_FLAG_V);
    harness_stop();
}

/* IRQ is a level and the CPU never changes it. */
static void test_irq_pin_is_a_level(void) {
    harness_start();
    poke(PROGRAM, 0xEA);
    poke(0xFFFE, 0x00);
    poke(0xFFFF, 0x04);
    M6502State state = regs();
    state.p = M6502_FLAG_U; /* I clear */
    set_regs(&state);
    m6502_set_irq(cpu, true);
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
    m6502_set_irq(cpu, false);
}

void run_api_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_create_needs_a_complete_bus);
    RUN_TEST(test_runs_on_a_trivial_bus);
    RUN_TEST(test_trace_without_peek_shows_registers_only);
    RUN_TEST(test_irq_pin_is_a_level);
    RUN_TEST(test_overflow_pin_sets_v_for_the_next_instruction);
    harness_stop();
}
