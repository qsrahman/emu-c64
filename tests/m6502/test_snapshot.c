/* Saving and restoring the CPU in the middle of an instruction. */
#include <stdio.h>
#include <string.h>

#include "harness.h"
#include "m6502.h"
#include "suites.h"
#include "unity.h"

/* Two systems, so that one can be restored from the other. */
typedef struct System {
    uint8_t ram[65536];
    M6502* cpu;
} System;

static uint8_t read_ram(void* context, uint16_t address) {
    return ((System*)context)->ram[address];
}

static void write_ram(void* context, uint16_t address, uint8_t value) {
    ((System*)context)->ram[address] = value;
}

static void attach(System* system) {
    const M6502Bus bus = { read_ram, write_ram, NULL, system };

    system->cpu = m6502_create(&bus);
    TEST_ASSERT_NOT_NULL(system->cpu);
}

/* A loop through most addressing modes, with a subroutine, a page crossing, a read-modify-write, a
 * stack round trip, a taken branch and a BRK, and handlers for IRQ and NMI. */
static void load_workload(System* system) {
    static const uint8_t main_loop[] = {
        0xA2, 0x05,             /* LDX #$05 */
        0xBD, 0xFE, 0x30,       /* LDA $30FE,X (crosses a page) */
        0x95, 0x10,             /* STA $10,X */
        0xFE, 0x00, 0x31,       /* INC $3100,X */
        0x20, 0x40, 0x02,       /* JSR $0240 */
        0x48, 0xA9, 0x7F, 0x68, /* PHA, LDA #$7F, PLA */
        0xB1, 0x20,             /* LDA ($20),Y */
        0x91, 0x22,             /* STA ($22),Y */
        0xCA, 0xD0, 0xF0,       /* DEX, BNE back */
        0x6D, 0x00, 0x31,       /* ADC $3100 */
        0x00, 0xEA,             /* BRK */
        0x4C, 0x00, 0x02,       /* JMP $0200 */
    };
    static const uint8_t subroutine[] = { 0xE6, 0x30, 0x2A, 0x60 }; /* INC $30, ROL A, RTS */
    static const uint8_t handler[] = { 0xE6, 0x31, 0x40 };          /* INC $31, RTI */

    memset(system->ram, 0, sizeof system->ram);
    memcpy(&system->ram[0x0200], main_loop, sizeof main_loop);
    memcpy(&system->ram[0x0240], subroutine, sizeof subroutine);
    memcpy(&system->ram[0x0300], handler, sizeof handler);
    system->ram[0xFFFA] = 0x00; /* NMI, IRQ and BRK all go to the handler; reset to the loop */
    system->ram[0xFFFB] = 0x03;
    system->ram[0xFFFC] = 0x00;
    system->ram[0xFFFD] = 0x02;
    system->ram[0xFFFE] = 0x00;
    system->ram[0xFFFF] = 0x03;
    system->ram[0x20] = 0x00;
    system->ram[0x21] = 0x32;
    system->ram[0x22] = 0x00;
    system->ram[0x23] = 0x33;
}

/* The pins' levels at a cycle: some IRQ, an NMI now and then, and RDY held in short bursts. */
static void drive_pins(System* system, unsigned t) {
    m6502_set_irq(system->cpu, t % 97 < 5);
    m6502_set_nmi(system->cpu, t % 211 == 0 || t % 211 == 1);
    m6502_set_rdy_hold(system->cpu, t % 53 < 3);
}

/* Field by field: the padding between them holds whatever was there before. */
static void assert_same(const M6502Snapshot* a, const M6502Snapshot* b, unsigned t) {
    char message[64];

#define SAME(field)                                                  \
    (void)snprintf(message, sizeof message, "cycle %u: " #field, t); \
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(a->field, b->field, message)
    SAME(registers.pc);
    SAME(registers.a);
    SAME(registers.x);
    SAME(registers.y);
    SAME(registers.sp);
    SAME(registers.p);
    SAME(cycles);
    SAME(sequence);
    SAME(opcode);
    SAME(step);
    SAME(access_step);
    SAME(accessing);
    SAME(address);
    SAME(base);
    SAME(pointer);
    SAME(data);
    SAME(jammed);
    SAME(held);
    SAME(irq_line);
    SAME(nmi_line);
    SAME(rdy_held);
    SAME(nmi_line_before);
    SAME(nmi_pending);
    SAME(prev_nmi_pending);
    SAME(irq_ready);
    SAME(prev_irq_ready);
#undef SAME
}

/* Every field set to something an ordinary run seldom has. */
static const M6502Snapshot poison = {
    .registers = { 0xFFFF, 0xFF, 0xFF, 0xFF, 0xFF, M6502_FLAG_U | M6502_FLAG_C | M6502_FLAG_N },
    .cycles = 0xFFFFFFFFFFull,
    .sequence = 1,
    .opcode = 0xFF,
    .step = 3,
    .access_step = 2,
    .accessing = true,
    .address = 0xFFFF,
    .base = 0xFFFF,
    .pointer = 0xFF,
    .data = 0xFF,
    .jammed = true,
    .held = true,
    .irq_line = true,
    .nmi_line = true,
    .rdy_held = true,
    .nmi_line_before = true,
    .nmi_pending = true,
    .prev_nmi_pending = true,
    .irq_ready = true,
    .prev_irq_ready = true,
};

/* At every cycle of a long run, a second CPU restored from the first one's snapshot and memory
 * does exactly what the first does next. */
static void test_a_restored_cpu_continues_exactly(void) {
    static System original;
    static System copy;
    unsigned max_step = 0;
    unsigned interrupts = 0;

    load_workload(&original);
    attach(&original);
    for (unsigned t = 0; t < 6000; t++) {
        M6502Snapshot saved;
        M6502Snapshot restored;
        M6502Snapshot after_original;
        M6502Snapshot after_copy;

        drive_pins(&original, t);
        m6502_get_snapshot(original.cpu, &saved);
        max_step = saved.step > max_step ? saved.step : max_step;
        interrupts += saved.sequence == 1 && saved.step == 1;

        /* A new CPU each time, so that it cannot follow the original by itself: every field has to
         * come from the snapshot. */
        attach(&copy);
        memcpy(copy.ram, original.ram, sizeof copy.ram);
        TEST_ASSERT_TRUE(m6502_set_snapshot(copy.cpu, &poison));
        TEST_ASSERT_TRUE(m6502_set_snapshot(copy.cpu, &saved));
        m6502_get_snapshot(copy.cpu, &restored);
        assert_same(&saved, &restored, t);

        m6502_tick(original.cpu);
        m6502_tick(copy.cpu);
        m6502_get_snapshot(original.cpu, &after_original);
        m6502_get_snapshot(copy.cpu, &after_copy);
        assert_same(&after_original, &after_copy, t);
        TEST_ASSERT_EQUAL_MEMORY(original.ram, copy.ram, sizeof original.ram);
        m6502_destroy(copy.cpu);
    }
    TEST_ASSERT_LESS_OR_EQUAL_UINT(8, max_step);
    TEST_ASSERT_GREATER_THAN_UINT(5, interrupts); /* the run really includes interrupts */
    m6502_destroy(original.cpu);
}

static void test_impossible_snapshots_are_refused_and_change_nothing(void) {
    M6502Snapshot good;
    M6502Snapshot bad;
    M6502Snapshot after;

    harness_start();
    m6502_get_snapshot(cpu, &good);

    bad = good;
    bad.sequence = 3;
    TEST_ASSERT_FALSE(m6502_set_snapshot(cpu, &bad));
    bad = good;
    bad.step = 9;
    TEST_ASSERT_FALSE(m6502_set_snapshot(cpu, &bad));
    bad = good;
    bad.access_step = 200;
    TEST_ASSERT_FALSE(m6502_set_snapshot(cpu, &bad));
    bad = good;
    bad.registers.p = 0; /* the unused bit is always set */
    TEST_ASSERT_FALSE(m6502_set_snapshot(cpu, &bad));
    bad = good;
    bad.registers.p = M6502_FLAG_U | M6502_FLAG_B; /* B exists only on the stack */
    TEST_ASSERT_FALSE(m6502_set_snapshot(cpu, &bad));

    m6502_get_snapshot(cpu, &after);
    assert_same(&good, &after, 0);
    harness_stop();
}

static void test_a_jammed_cpu_stays_jammed(void) {
    M6502Snapshot saved;
    System system = { 0 };

    attach(&system);
    system.ram[0xFFFC] = 0x00;
    system.ram[0xFFFD] = 0x02;
    system.ram[0x0200] = 0x02;    /* JAM */
    (void)m6502_step(system.cpu); /* reset */
    (void)m6502_step(system.cpu);
    TEST_ASSERT_TRUE(m6502_is_jammed(system.cpu));
    m6502_get_snapshot(system.cpu, &saved);
    m6502_destroy(system.cpu);

    attach(&system);
    TEST_ASSERT_FALSE(m6502_is_jammed(system.cpu));
    TEST_ASSERT_TRUE(m6502_set_snapshot(system.cpu, &saved));
    TEST_ASSERT_TRUE(m6502_is_jammed(system.cpu));
    m6502_destroy(system.cpu);
}

void run_snapshot_tests(void) {
    RUN_TEST(test_a_restored_cpu_continues_exactly);
    RUN_TEST(test_a_jammed_cpu_stays_jammed);
    RUN_TEST(test_impossible_snapshots_are_refused_and_change_nothing);
}
