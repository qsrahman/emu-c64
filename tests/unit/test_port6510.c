/* The 6510 processor port in front of a CPU, and the RAM behind it. */
#include "hardware/port6510.h"
#include "m6502.h"
#include "memory/memory.h"
#include "suites.h"
#include "unity.h"

#define PROGRAM 0x0200u

/* An m6502_t whose bus is the port, in front of 64 KiB of RAM: the C64's arrangement without the PLA. */
static C64Ram* ram;
static C64Port* port;
static m6502_t cpu;

static void start(void) {
    C64Error error = { 0 };
    C64Bus system;
    m6502_bus_t cpu_bus;
    m6502_step_result_t step;
    const m6502_registers_t initial = { .pc = PROGRAM, .sp = 0xFD };

    ram = c64_ram_create(&error);
    TEST_ASSERT_NOT_NULL(ram);
    system = c64_ram_bus(ram);
    port = c64_port_create(&system, &error);
    TEST_ASSERT_NOT_NULL(port);
    cpu_bus = c64_port_bus(port);
    TEST_ASSERT_EQUAL_INT(M6502_OK, m6502_init(&cpu, &cpu_bus, NULL));
    TEST_ASSERT_EQUAL_INT(M6502_OK, m6502_reset(&cpu));
    TEST_ASSERT_EQUAL_INT(M6502_OK, m6502_step_instruction(&cpu, &step)); /* the reset */
    TEST_ASSERT_EQUAL_INT(M6502_OK, m6502_set_registers(&cpu, &initial));
}

static void stop(void) {
    c64_port_destroy(port);
    c64_ram_destroy(ram);
    port = NULL;
    ram = NULL;
}

static void run_at(unsigned pc, const C64Byte* program, unsigned length, int instructions) {
    m6502_registers_t state;
    m6502_step_result_t step;

    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_ram_load(ram, (C64Word)pc, program, length, NULL));
    (void)m6502_get_registers(&cpu, &state);
    state.pc = (C64Word)pc;
    TEST_ASSERT_EQUAL_INT(M6502_OK, m6502_set_registers(&cpu, &state));
    for (int i = 0; i < instructions; i++) {
        (void)m6502_step_instruction(&cpu, &step);
    }
}

static C64Byte reg_a(void) {
    m6502_registers_t state;
    (void)m6502_get_registers(&cpu, &state);
    return state.a;
}

static void test_processor_port(void) {
    /* LDA #$2F : STA $00 : LDA #$37 : STA $01 : LDA $01 */
    static const C64Byte setup[] = { 0xA9, 0x2F, 0x85, 0x00, 0xA9, 0x37, 0x85, 0x01, 0xA5, 0x01 };
    static const C64Byte read_port[] = { 0xA5, 0x01 };
    static const C64Byte read_direction[] = { 0xA5, 0x00 };

    start();
    /* All inputs after reset: the motor bit reads low, and so do bits 3, 6 and 7, never driven. */
    TEST_ASSERT_EQUAL_HEX8(0x17, c64_port_pins(port));
    run_at(PROGRAM, setup, sizeof setup, 5);
    TEST_ASSERT_EQUAL_HEX8(0x37, reg_a()); /* outputs from the latch */
    TEST_ASSERT_EQUAL_HEX8(0x37, c64_port_pins(port));
    /* The writes reach the bus too. This one has nothing but RAM, which takes the CPU's byte; in
     * the machine it takes the VIC-II's. */
    TEST_ASSERT_EQUAL_HEX8(0x2F, c64_ram_read(ram, 0));
    TEST_ASSERT_EQUAL_HEX8(0x37, c64_ram_read(ram, 1));

    c64_port_set_inputs(port, 0x00);
    run_at(PROGRAM, read_port, sizeof read_port, 1);
    TEST_ASSERT_EQUAL_HEX8(0x27, reg_a()); /* $37 & $2F: input pins now read low */
    run_at(PROGRAM, read_direction, sizeof read_direction, 1);
    TEST_ASSERT_EQUAL_HEX8(0x2F, reg_a());

    c64_port_reset(port); /* all inputs again, which are low here */
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_port_pins(port));
    stop();
}

/* ANE mixes a chip-dependent value into A: with A and X all ones but for that, the result shows
 * it. The CPU's default is $EE. */
static void test_ane_uses_the_default_magic(void) {
    static const C64Byte ane[] = { 0xA9, 0x00, 0xA2, 0xFF, 0x8B, 0xFF }; /* LDA, LDX, ANE #$FF */

    start();
    run_at(PROGRAM, ane, sizeof ane, 3);
    TEST_ASSERT_EQUAL_HEX8(0xEE, reg_a());
    stop();
}

static C64Byte reg_x(void) {
    m6502_registers_t state;
    (void)m6502_get_registers(&cpu, &state);
    return state.x;
}

/* LXA takes the same constant, and neither it nor ANE changes when RDY holds the cycle that
 * fetches the operand: the VIC-II does that in a C64. */
static void test_unstable_opcodes_give_the_same_result_with_a_held_cycle(void) {
    static const C64Byte lxa[] = { 0xA9, 0x00, 0xA2, 0xFF, 0xAB, 0xFF }; /* LDA, LDX, LXA #$FF */
    static const C64Byte ane[] = { 0xA9, 0x00, 0xA2, 0xFF, 0x8B, 0xFF };
    m6502_tick_result_t result;

    start();
    run_at(PROGRAM, lxa, sizeof lxa, 3);
    TEST_ASSERT_EQUAL_HEX8(0xEE, reg_a());
    TEST_ASSERT_EQUAL_HEX8(0xEE, reg_x());

    run_at(PROGRAM, ane, sizeof ane, 2);
    (void)m6502_tick(&cpu, NULL, &result); /* the opcode fetch */
    (void)m6502_set_rdy_line(&cpu, false);
    for (int i = 0; i < 3; i++) {
        (void)m6502_tick(&cpu, NULL, &result); /* the operand fetch, held */
        TEST_ASSERT_EQUAL_INT(M6502_TICK_PROGRESS, result);
    }
    (void)m6502_set_rdy_line(&cpu, true);
    (void)m6502_tick(&cpu, NULL, &result);
    TEST_ASSERT_EQUAL_INT(M6502_TICK_INSTRUCTION_COMPLETE, result);
    TEST_ASSERT_EQUAL_HEX8(0xEE, reg_a());
    stop();
}

/* Bits 6 and 7 are connected to nothing: as inputs they keep what was last driven out. */
static void test_unconnected_port_bits_hold_their_level(void) {
    start();
    c64_port_write(port, 0, 0xC0, C64_BUS_CPU);
    c64_port_write(port, 1, 0x80, C64_BUS_CPU);
    c64_port_write(port, 0, 0x00, C64_BUS_CPU);
    TEST_ASSERT_EQUAL_HEX8(0x80, c64_port_pins(port) & 0xC0);
    c64_port_write(port, 1, 0x40, C64_BUS_CPU); /* the latch changes, the pins do not */
    TEST_ASSERT_EQUAL_HEX8(0x80, c64_port_pins(port) & 0xC0);
    c64_port_write(port, 0, 0xC0, C64_BUS_CPU);
    TEST_ASSERT_EQUAL_HEX8(0x40, c64_port_pins(port) & 0xC0);
    stop();
}

/* The port works against any bus, with no CPU. */
static void test_port_forwards_other_addresses(void) {
    C64Error error = { 0 };
    C64Bus ram_bus;
    m6502_bus_t bus;
    C64Port* alone;

    start();
    ram_bus = c64_ram_bus(ram);
    alone = c64_port_create(&ram_bus, &error);
    TEST_ASSERT_NOT_NULL(alone);
    bus = c64_port_bus(alone);

    bus.write(bus.context, 0x0002, 0x42, M6502_ACCESS_DATA);
    bus.write(bus.context, 0x0000, 0xFF, M6502_ACCESS_DATA);
    bus.write(bus.context, 0x0001, 0x35, M6502_ACCESS_DATA);
    TEST_ASSERT_EQUAL_HEX8(0x42, c64_ram_read(ram, 2));
    TEST_ASSERT_EQUAL_HEX8(0x35, c64_ram_read(ram, 1)); /* a CPU write reaches the bus */
    c64_port_write(alone, 0x0001, 0x36, C64_BUS_DEBUG);
    TEST_ASSERT_EQUAL_HEX8(0x35, c64_ram_read(ram, 1)); /* a debugger's does not */
    c64_port_write(alone, 0x0001, 0x35, C64_BUS_DEBUG);
    TEST_ASSERT_EQUAL_HEX8(0x42, bus.peek(bus.context, 0x0002));
    TEST_ASSERT_EQUAL_HEX8(0x35, bus.peek(bus.context, 0x0001));
    c64_port_destroy(alone);
    c64_port_destroy(NULL);
    TEST_ASSERT_NULL(c64_port_create(NULL, &error));
    stop();
}

static void test_ram_boundaries(void) {
    static const C64Byte data[] = { 1, 2 };
    C64Error error = { 0 };

    start();
    c64_ram_write(ram, 0x0000, 0xAA);
    c64_ram_write(ram, 0xFFFF, 0xBB);
    TEST_ASSERT_EQUAL_HEX8(0xAA, c64_ram_read(ram, 0x0000));
    TEST_ASSERT_EQUAL_HEX8(0xBB, c64_ram_read(ram, 0xFFFF));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_ram_load(ram, 0xFFFE, data, 2, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_ram_load(ram, 0xFFFF, data, 2, &error));
    TEST_ASSERT_EQUAL_HEX8(2, c64_ram_read(ram, 0xFFFF)); /* the failed load wrote nothing */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_ram_load(ram, 0, NULL, 1, &error));
    stop();
}

void run_port6510_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_processor_port);
    RUN_TEST(test_ane_uses_the_default_magic);
    RUN_TEST(test_unstable_opcodes_give_the_same_result_with_a_held_cycle);
    RUN_TEST(test_unconnected_port_bits_hold_their_level);
    RUN_TEST(test_port_forwards_other_addresses);
    RUN_TEST(test_ram_boundaries);
}
