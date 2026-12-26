/* Decimal mode, interrupts, bus sequences, undocumented opcodes, trace. */
#include <stdio.h>
#include <string.h>

#include "harness.h"
#include "opcodes.h"
#include "suites.h"
#include "unity.h"

/* ---- decimal mode ---- */

static void test_decimal_adc_and_sbc(void) {
    /* {opcode, a, operand, p before, a after, p after} */
    static const uint8_t cases[][6] = {
        { 0x69, 0x09, 0x01, 0x28, 0x10, 0x28 }, { 0x69, 0x19, 0x28, 0x29, 0x48, 0x28 },
        { 0x69, 0x99, 0x01, 0x28, 0x00, 0xA9 }, /* NMOS: Z clear and N set despite result 00 */
        { 0x69, 0x79, 0x00, 0x29, 0x80, 0xE8 }, /* N and V from the half-adjusted sum */
        { 0xE9, 0x10, 0x01, 0x29, 0x09, 0x29 }, { 0xE9, 0x00, 0x01, 0x29, 0x99, 0xA8 },
        { 0xE9, 0x50, 0x50, 0x29, 0x00, 0x2B },
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const M6502State before = { PROGRAM, cases[i][1], 0, 0, 0xFD, cases[i][3] };
        char label[16];

        (void)snprintf(label, sizeof label, "case %u", (unsigned)i);
        harness_start();
        poke(PROGRAM, cases[i][0]);
        poke(PROGRAM + 1, cases[i][2]);
        set_regs(&before);
        (void)step();
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(cases[i][4], regs().a, label);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(cases[i][5], regs().p, label);
    }
}

/* ---- reset and interrupts ---- */

/* NOPs at PROGRAM; IRQ handler at $0400 and NMI handler at $0500, both NOPs. */
static void interrupt_setup(uint8_t p) {
    M6502State state = { .pc = PROGRAM, .sp = 0xFD };

    harness_start();
    for (unsigned i = 0; i < 16; i++) {
        poke(PROGRAM + i, 0xEA);
        poke(0x0400 + i, 0xEA);
        poke(0x0500 + i, 0xEA);
    }
    poke(0xFFFA, 0x00);
    poke(0xFFFB, 0x05);
    poke(0xFFFE, 0x00);
    poke(0xFFFF, 0x04);
    state.p = p;
    set_regs(&state);
}

static void test_reset_sequence(void) {
    const M6502State before = { PROGRAM, 0x11, 0x22, 0x33, 0x00, 0xE9 };
    M6502State after;

    harness_start();
    poke(0xFFFC, 0x34);
    poke(0xFFFD, 0x12);
    poke(PROGRAM, 0xEA);
    set_regs(&before);
    m6502_tick(cpu); /* reset must abandon an instruction in progress */
    m6502_reset(cpu);

    TEST_ASSERT_EQUAL_UINT(7, step());
    after = regs();
    TEST_ASSERT_EQUAL_HEX16(0x1234, after.pc);
    TEST_ASSERT_EQUAL_HEX8(0xFD, after.sp);
    TEST_ASSERT_EQUAL_HEX8(0xED, after.p); /* only I changes */
    TEST_ASSERT_EQUAL_HEX8(0x11, after.a);
    TEST_ASSERT_EQUAL_HEX8(0x22, after.x);
    TEST_ASSERT_EQUAL_HEX8(0x33, after.y);
    for (unsigned i = 0; i < bus_log_count; i++) {
        TEST_ASSERT_FALSE_MESSAGE(bus_log[i].write, "reset must not write");
    }
}

static void test_irq(void) {
    interrupt_setup(0x21);
    m6502_set_irq(cpu, true);
    TEST_ASSERT_EQUAL_UINT(2, step()); /* asserted during this NOP */
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
    TEST_ASSERT_EQUAL_HEX8(0x25, regs().p);
    TEST_ASSERT_EQUAL_HEX8(0x02, peek_ram(0x01FD));
    TEST_ASSERT_EQUAL_HEX8(0x01, peek_ram(0x01FC));
    TEST_ASSERT_EQUAL_HEX8(0x21, peek_ram(0x01FB)); /* B clear */
    TEST_ASSERT_EQUAL_UINT(2, step());              /* I now masks the still-asserted line */
    TEST_ASSERT_EQUAL_HEX16(0x0401, regs().pc);
}

static void test_irq_is_masked_by_i(void) {
    interrupt_setup(0x24);
    m6502_set_irq(cpu, true);
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT(2, step());
    }
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 4, regs().pc);
}

static void test_cli_sei_and_plp_take_effect_one_instruction_late(void) {
    interrupt_setup(0x24);
    poke(PROGRAM, 0x58); /* CLI */
    m6502_set_irq(cpu, true);
    (void)step();
    (void)step(); /* one more instruction runs */
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 2, regs().pc);
    TEST_ASSERT_EQUAL_UINT(7, step());

    interrupt_setup(0x20);
    poke(PROGRAM, 0x78); /* SEI */
    m6502_tick(cpu);
    m6502_set_irq(cpu, true); /* arrives during SEI's last cycle: not polled */
    m6502_tick(cpu);
    TEST_ASSERT_EQUAL_UINT(2, step());

    interrupt_setup(0x20);
    poke(PROGRAM, 0x78);
    m6502_set_irq(cpu, true); /* asserted before SEI polls: still taken after it */
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX8(0x24, peek_ram(0x01FB)); /* with I already set */

    interrupt_setup(0x24);
    poke(PROGRAM, 0x28); /* PLP */
    poke(0x01FE, 0x20);  /* pulls I clear */
    m6502_set_irq(cpu, true);
    (void)step();
    TEST_ASSERT_EQUAL_UINT(2, step()); /* one more instruction runs */
    TEST_ASSERT_EQUAL_UINT(7, step());
}

static void test_rti_unmasks_immediately(void) {
    interrupt_setup(0x24);
    poke(PROGRAM, 0x40); /* RTI to $0203 with I clear */
    poke(0x01FE, 0x20);
    poke(0x01FF, 0x03);
    poke(0x0100, 0x02);
    m6502_set_irq(cpu, true);
    (void)step();
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 3, regs().pc);
    TEST_ASSERT_EQUAL_UINT(7, step());
}

static void test_nmi_is_edge_triggered_and_ignores_i(void) {
    interrupt_setup(0x24);
    m6502_set_nmi(cpu, true);
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT(2, step()); /* held low: no second NMI */
    }
    m6502_set_nmi(cpu, false);
    (void)step();
    m6502_set_nmi(cpu, true);
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
}

static void test_nmi_wins_over_irq(void) {
    interrupt_setup(0x20);
    m6502_set_irq(cpu, true);
    m6502_set_nmi(cpu, true);
    (void)step();
    (void)step();
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
}

static void test_nmi_hijacks_brk(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0x00);
    m6502_tick(cpu);
    m6502_tick(cpu);
    m6502_set_nmi(cpu, true);
    (void)step(); /* the rest of BRK */
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
    TEST_ASSERT_EQUAL_HEX8(0x30, peek_ram(0x01FB)); /* B still set */
}

/* Reset, BRK, IRQ and NMI do not poll, so an NMI arriving after the vector is chosen waits for
 * the first instruction of the handler. */
static void expect_one_handler_instruction_before_nmi(uint16_t handler) {
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_HEX16(handler + 1, regs().pc);
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
}

static void test_nmi_late_in_a_sequence_waits_one_instruction(void) {
    for (int cycle = 5; cycle <= 7; cycle++) {
        interrupt_setup(0x20);
        poke(PROGRAM, 0x00); /* BRK */
        for (int i = 1; i <= 7; i++) {
            if (i == cycle) {
                m6502_set_nmi(cpu, true);
            }
            m6502_tick(cpu);
        }
        expect_one_handler_instruction_before_nmi(0x0400);

        interrupt_setup(0x20);
        m6502_set_irq(cpu, true);
        (void)step(); /* the NOP that polls the IRQ */
        for (int i = 1; i <= 7; i++) {
            if (i == cycle) {
                m6502_set_nmi(cpu, true);
            }
            m6502_tick(cpu);
        }
        expect_one_handler_instruction_before_nmi(0x0400);
    }

    interrupt_setup(0x20);
    poke(0xFFFC, 0x00);
    poke(0xFFFD, 0x04);
    m6502_reset(cpu);
    for (int i = 0; i < 6; i++) {
        m6502_tick(cpu);
    }
    m6502_set_nmi(cpu, true); /* in reset's last cycle */
    (void)step();
    expect_one_handler_instruction_before_nmi(0x0400);
}

static void test_taken_branch_delays_a_late_irq(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0xD0); /* BNE +0, taken */
    poke(PROGRAM + 1, 0x00);
    m6502_tick(cpu);
    m6502_set_irq(cpu, true); /* during the operand fetch */
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(2, step()); /* one more instruction, unlike after other opcodes */
    TEST_ASSERT_EQUAL_UINT(7, step());
}

/* Ticks BRK or an IRQ entry with NMI raised in cycles from..to and, if stall is not 0, RDY low for
 * one extra tick before that cycle. */
static void run_sequence_with_nmi(int from, int to, int stall) {
    for (int cycle = 1; cycle <= 7; cycle++) {
        m6502_set_nmi(cpu, cycle >= from && cycle <= to);
        if (cycle == stall) {
            m6502_set_rdy_hold(cpu, true);
            m6502_tick(cpu);
            m6502_set_rdy_hold(cpu, false);
        }
        m6502_tick(cpu);
    }
}

/* Expects only the handler's NOPs from here: no NMI is left over. */
static void expect_no_nmi(void) {
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT(2, step());
    }
}

static void test_late_nmi_edges_can_be_lost(void) {
    /* Too late for BRK's vector and released before cycle 7. */
    interrupt_setup(0x20);
    poke(PROGRAM, 0x00);
    run_sequence_with_nmi(5, 6, 0);
    expect_no_nmi();

    /* A second edge during an NMI sequence is lost through cycle 6, even if the line stays. */
    for (int cycle = 3; cycle <= 6; cycle++) {
        interrupt_setup(0x20);
        m6502_set_nmi(cpu, true);
        (void)step(); /* the NOP that polls the NMI */
        for (int i = 1; i <= 7; i++) {
            m6502_set_nmi(cpu, i != cycle - 1);
            m6502_tick(cpu);
        }
        expect_no_nmi();
    }
}

static void test_held_last_cycle_lets_a_late_nmi_in_first(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0x00);
    run_sequence_with_nmi(5, 7, 7);
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
}

static void test_taken_branch_delays_a_late_nmi(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0xD0); /* BNE +0, taken */
    poke(PROGRAM + 1, 0x00);
    m6502_tick(cpu);
    m6502_set_nmi(cpu, true); /* during the operand fetch */
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(7, step());
}

static void test_page_crossing_branch_keeps_its_first_poll(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0xD0); /* BNE $0182, into the previous page */
    poke(PROGRAM + 1, 0x80);
    poke(0x0182, 0xEA);
    m6502_set_irq(cpu, true);
    m6502_tick(cpu);
    m6502_set_irq(cpu, false);
    TEST_ASSERT_EQUAL_UINT(3, step());
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
}

static void test_held_cycle_does_not_cancel_a_seen_irq(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0xA5); /* LDA $10 */
    poke(PROGRAM + 1, 0x10);
    m6502_set_irq(cpu, true);
    m6502_tick(cpu);
    m6502_tick(cpu);
    m6502_set_irq(cpu, false);
    m6502_set_rdy_hold(cpu, true);
    m6502_tick(cpu);
    m6502_set_rdy_hold(cpu, false);
    m6502_tick(cpu);
    TEST_ASSERT_EQUAL_UINT(7, step());
}

/* Runs one instruction with RDY low for one tick before the given cycle. */
static void step_with_stall(int before) {
    bus_log_count = 0;
    for (int cycle = 1; cycle == 1 || !m6502_at_boundary(cpu); cycle++) {
        if (cycle == before) {
            m6502_set_rdy_hold(cpu, true);
            m6502_tick(cpu);
            m6502_set_rdy_hold(cpu, false);
        }
        m6502_tick(cpu);
    }
}

/* The chip fixes the address's high byte while it is held, so the next access has it. */
static void test_rdy_hold_lets_the_page_fix_happen(void) {
    const M6502State x_is_1 = { PROGRAM, 0, 1, 0, 0xFD, 0x20 };

    harness_start();
    poke(PROGRAM, 0xBD); /* LDA $30FF,X */
    poke(PROGRAM + 1, 0xFF);
    poke(PROGRAM + 2, 0x30);
    set_regs(&x_is_1);
    step_with_stall(4);
    TEST_ASSERT_EQUAL_UINT(5, bus_log_count);
    TEST_ASSERT_EQUAL_HEX16(0x3100, bus_log[3].address);
    TEST_ASSERT_EQUAL_HEX16(0x3100, bus_log[4].address);

    harness_start();
    poke(0x02FD, 0xD0); /* BNE $0300, into the next page */
    poke(0x02FE, 0x01);
    set_regs(&(M6502State){ 0x02FD, 0, 0, 0, 0xFD, 0x20 });
    step_with_stall(4);
    TEST_ASSERT_EQUAL_UINT(4, bus_log_count);
    TEST_ASSERT_EQUAL_HEX16(0x0300, bus_log[3].address);
}

/* ---- bus sequences ---- */

static void expect_bus(const BusAccess* expected, unsigned count) {
    TEST_ASSERT_EQUAL_UINT(count, bus_log_count);
    for (unsigned i = 0; i < count; i++) {
        char label[16];
        (void)snprintf(label, sizeof label, "cycle %u", i + 1);
        TEST_ASSERT_EQUAL_HEX16_MESSAGE(expected[i].address, bus_log[i].address, label);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(expected[i].value, bus_log[i].value, label);
        TEST_ASSERT_EQUAL_MESSAGE(expected[i].write, bus_log[i].write, label);
    }
}

static void test_dummy_accesses(void) {
    static const uint8_t rmw[] = { 0xEE, 0x00, 0x30 };  /* INC $3000 */
    static const uint8_t load[] = { 0xBD, 0xFF, 0x30 }; /* LDA $30FF,X */
    const M6502State x_is_1 = { PROGRAM, 0, 1, 0, 0xFD, 0x20 };

    harness_start();
    load_program(PROGRAM, rmw, sizeof rmw);
    poke(0x3000, 0x41);
    (void)step();
    expect_bus((const BusAccess[]){ { 0x200, 0xEE, false },
                                    { 0x201, 0x00, false },
                                    { 0x202, 0x30, false },
                                    { 0x3000, 0x41, false },
                                    { 0x3000, 0x41, true },
                                    { 0x3000, 0x42, true } },
               6);

    harness_start();
    load_program(PROGRAM, load, sizeof load);
    poke(0x3000, 0x11);
    poke(0x3100, 0x22);
    set_regs(&x_is_1);
    (void)step();
    expect_bus((const BusAccess[]){ { 0x200, 0xBD, false },
                                    { 0x201, 0xFF, false },
                                    { 0x202, 0x30, false },
                                    { 0x3000, 0x11, false },
                                    { 0x3100, 0x22, false } },
               5);
}

static void test_cycle_counter_and_boundaries(void) {
    harness_start();
    TEST_ASSERT_EQUAL_UINT64(7, m6502_cycles(cpu));
    poke(PROGRAM, 0xEA);
    TEST_ASSERT_TRUE(m6502_at_boundary(cpu));
    m6502_tick(cpu);
    TEST_ASSERT_FALSE(m6502_at_boundary(cpu));
    m6502_tick(cpu);
    TEST_ASSERT_TRUE(m6502_at_boundary(cpu));
    TEST_ASSERT_EQUAL_UINT64(9, m6502_cycles(cpu));
}

/* ---- RDY and line sources ---- */

/* Holds the CPU for a few cycles before its next read, with the IRQ line going low meanwhile. */
static void hold_with_irq(void) {
    m6502_set_rdy_hold(cpu, true);
    m6502_set_irq(cpu, true);
    for (int i = 0; i < 3; i++) {
        m6502_tick(cpu);
    }
    m6502_set_rdy_hold(cpu, false);
}

/* NOP: the IRQ arrives while its second cycle is held and is taken right after it. */
static void test_irq_arriving_while_held_is_taken_after_the_instruction(void) {
    interrupt_setup(0x20);
    m6502_tick(cpu);
    hold_with_irq();
    m6502_tick(cpu);
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
}

/* CLI changes I while held in its second cycle, so a waiting IRQ does not wait for the next
 * instruction; SEI likewise masks one that arrives then. */
static void test_cli_and_sei_change_i_while_held(void) {
    interrupt_setup(0x24);
    poke(PROGRAM, 0x58); /* CLI */
    m6502_tick(cpu);
    hold_with_irq();
    m6502_tick(cpu);
    TEST_ASSERT_EQUAL_UINT(7, step());

    interrupt_setup(0x20);
    poke(PROGRAM, 0x78); /* SEI */
    m6502_tick(cpu);
    hold_with_irq();
    m6502_tick(cpu);
    TEST_ASSERT_EQUAL_UINT(2, step());
}

/* Runs one instruction with RDY held before every cycle it can stop. Returns the accesses. */
static unsigned run_stalling(BusAccess* out, unsigned capacity) {
    unsigned count = 0;

    do {
        bus_log_count = 0;
        m6502_set_rdy_hold(cpu, true);
        m6502_tick(cpu);
        if (bus_log_count != 0) {
            TEST_ASSERT_TRUE_MESSAGE(bus_log[0].write, "a read got through while RDY was low");
        } else {
            m6502_set_rdy_hold(cpu, false);
            m6502_tick(cpu);
            TEST_ASSERT_EQUAL_UINT(1, bus_log_count);
            TEST_ASSERT_FALSE_MESSAGE(bus_log[0].write, "a write was delayed by RDY");
        }
        TEST_ASSERT_TRUE(count < capacity);
        out[count++] = bus_log[0];
    } while (!m6502_at_boundary(cpu) && !m6502_is_jammed(cpu));
    m6502_set_rdy_hold(cpu, false);
    return count;
}

static void test_rdy_stops_reads_and_never_writes(void) {
    for (unsigned value = 0; value < 256; value++) {
        const M6502State state = { PROGRAM, 0x35, 0x81, 0xF0, 0xF0, 0x20 };
        BusAccess normal[8];
        BusAccess stalled[8];
        unsigned normal_count;

        for (int pass = 0; pass < 2; pass++) {
            harness_start();
            poke(PROGRAM, value);
            poke(PROGRAM + 1, 0x90);
            poke(PROGRAM + 2, 0x30);
            set_regs(&state);
            if (pass == 0) {
                (void)step();
                normal_count = bus_log_count;
                memcpy(normal, bus_log, sizeof normal);
            } else {
                TEST_ASSERT_EQUAL_UINT(normal_count, run_stalling(stalled, 8));
            }
        }
        /* SHA, SHX, SHY and TAS write a different value when stopped just before the write:
         * test_high_byte_stores covers that. */
        const M6502Mnemonic mnemonic = m6502_opcode((uint8_t)value).mnemonic;
        if (mnemonic >= M6502_OP_SHA && mnemonic <= M6502_OP_TAS) {
            continue;
        }
        for (unsigned i = 0; i < normal_count; i++) {
            /* A held read just before the page fix comes out at the fixed address, which is the
             * next access's: same low byte, another high one. */
            const bool fixed = i + 1 < normal_count && !normal[i].write &&
                               normal[i].address != normal[i + 1].address &&
                               (normal[i].address & 0xFFu) == (normal[i + 1].address & 0xFFu);

            TEST_ASSERT_EQUAL_HEX16(normal[i + (fixed ? 1u : 0u)].address, stalled[i].address);
            if (!fixed) {
                TEST_ASSERT_EQUAL_HEX8(normal[i].value, stalled[i].value);
            }
        }
    }
}

/* Asserting a line that is already asserted changes nothing: only the edge triggers an NMI. */
static void test_asserted_nmi_does_not_retrigger(void) {
    interrupt_setup(0x20);
    m6502_set_nmi(cpu, true);
    (void)step();
    (void)step(); /* the NMI sequence */
    m6502_set_nmi(cpu, true);
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(2, step());
}

/* An NMI edge in the first six cycles of reset is never taken; the netlist keeps one in the seventh
 * (the test above). */
static void test_nmi_edge_early_in_reset_is_dropped(void) {
    for (int ticks = 0; ticks < 6; ticks++) {
        interrupt_setup(0x20);
        poke(0xFFFC, PROGRAM & 0xFF);
        poke(0xFFFD, PROGRAM >> 8);
        m6502_reset(cpu);
        for (int i = 0; i < ticks; i++) {
            m6502_tick(cpu);
        }
        m6502_set_nmi(cpu, true);
        (void)step(); /* the rest of reset */
        for (int i = 0; i < 3; i++) {
            TEST_ASSERT_EQUAL_UINT(2, step()); /* no NMI sequence in between */
        }
    }
}

/* ---- all 256 opcodes ---- */

static void test_every_opcode_value_is_defined(void) {
    for (unsigned value = 0; value < 256; value++) {
        const M6502State state = { PROGRAM, 0xFF, 0xFF, 0xFF, 0x00, 0xEF };
        harness_start();
        poke(PROGRAM, value);
        poke(PROGRAM + 1, 0xFF);
        poke(PROGRAM + 2, 0xFF);
        set_regs(&state);
        TEST_ASSERT_TRUE(step() <= 8);
        TEST_ASSERT_EQUAL(m6502_opcode(value & 0xFF).mnemonic == M6502_OP_JAM,
                          m6502_is_jammed(cpu));
    }
}

/* Runs one instruction at PROGRAM with a two-byte operand. With hold, RDY is held over the cycle
 * before the write, the dummy read at the indexed address. */
static void run_store(uint8_t opcode, uint16_t operand, const M6502State* before, unsigned hold) {
    harness_start();
    poke(PROGRAM, opcode);
    poke(PROGRAM + 1, (uint8_t)operand);
    poke(PROGRAM + 2, (uint8_t)(operand >> 8));
    set_regs(before);
    bus_log_count = 0;
    for (unsigned i = 0; i < 3; i++) {
        m6502_tick(cpu);
    }
    m6502_set_rdy_hold(cpu, true);
    for (unsigned i = 0; i < hold; i++) {
        m6502_tick(cpu);
    }
    m6502_set_rdy_hold(cpu, false);
    m6502_tick(cpu);
    m6502_tick(cpu);
}

static void test_high_byte_stores(void) {
    /* A, X, Y, SP */
    const M6502State before = { PROGRAM, 0xFF, 0x5F, 0x10, 0xFD, 0x20 };

    run_store(0x9F, 0x3000, &before, 0); /* SHA $3000,Y: A & X & $31 */
    TEST_ASSERT_EQUAL_HEX8(0x11, peek_ram(0x3010));
    run_store(0x9E, 0x3000, &before, 0); /* SHX $3000,Y */
    TEST_ASSERT_EQUAL_HEX8(0x11, peek_ram(0x3010));
    run_store(0x9C, 0x3000, &before, 0); /* SHY $3000,X: Y & $31 */
    TEST_ASSERT_EQUAL_HEX8(0x10, peek_ram(0x305F));
    run_store(0x9B, 0x3000, &before, 0); /* TAS $3000,Y also loads SP */
    TEST_ASSERT_EQUAL_HEX8(0x11, peek_ram(0x3010));
    TEST_ASSERT_EQUAL_HEX8(0x5F, regs().sp);

    /* Crossing a page, the value stored replaces the high byte of the address. */
    run_store(0x9E, 0x30F8, &before, 0);
    TEST_ASSERT_EQUAL_HEX8(0x11, peek_ram(0x1108));

    /* Stopped by DMA just before the write, the mask is gone. */
    run_store(0x9E, 0x3000, &before, 3);
    TEST_ASSERT_EQUAL_HEX8(0x5F, peek_ram(0x3010));

    /* Stopped there when the index crosses a page, the chip already has the replaced high byte, so
     * the read that gets through uses it (checked against perfect6502). */
    static const struct {
        uint8_t opcode;
        uint16_t address;
    } crossing[] = { { 0x9F, 0x1108 }, { 0x9E, 0x1108 }, { 0x9C, 0x1057 }, { 0x9B, 0x1108 } };

    for (size_t i = 0; i < sizeof crossing / sizeof crossing[0]; i++) {
        run_store(crossing[i].opcode, 0x30F8, &before, 3);
        TEST_ASSERT_EQUAL_HEX16(crossing[i].address, bus_log[3].address);
        TEST_ASSERT_EQUAL_HEX16(crossing[i].address, bus_log[4].address);
    }
}

static void test_ane_and_lxa(void) {
    const M6502State before = { PROGRAM, 0x11, 0xF7, 0x00, 0xFD, 0x20 };

    harness_start();
    poke(PROGRAM, 0x8B); /* ANE #: (A | $EE) & X & operand */
    poke(PROGRAM + 1, 0x7F);
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_HEX8(0x77, regs().a);

    harness_start();
    poke(PROGRAM, 0xAB); /* LXA #: (A | $EE) & operand, into A and X */
    poke(PROGRAM + 1, 0x93);
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_HEX8(0x93, regs().a);
    TEST_ASSERT_EQUAL_HEX8(0x93, regs().x);
}

static void test_jam_stays_jammed_until_reset(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0x02);
    poke(0xFFFC, 0x00);
    poke(0xFFFD, 0x04);
    (void)step();
    TEST_ASSERT_TRUE(m6502_is_jammed(cpu));
    m6502_set_nmi(cpu, true);
    for (int i = 0; i < 20; i++) {
        TEST_ASSERT_EQUAL_UINT(1, step());
        TEST_ASSERT_EQUAL_HEX16(i == 1 || i == 2 ? 0xFFFE : 0xFFFF, bus_log[0].address);
    }
    m6502_reset(cpu);
    TEST_ASSERT_FALSE(m6502_is_jammed(cpu));
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
}

/* ---- the SO pin ---- */

/* Runs the program for the given ticks, lets SO fall in the last one and returns whether V is set. */
static bool so_in_tick(const uint8_t* program, unsigned length, unsigned ticks) {
    const M6502State state = { .pc = PROGRAM, .sp = 0xFD, .p = M6502_FLAG_U };

    harness_start();
    load_program(PROGRAM, program, length);
    set_regs(&state);
    for (unsigned i = 0; i < ticks; i++) {
        m6502_tick(cpu);
    }
    m6502_set_overflow(cpu);
    return (regs().p & M6502_FLAG_V) != 0;
}

static void test_so_loses_to_an_instruction_that_writes_v(void) {
    static const uint8_t nop[] = { 0xEA, 0xEA };
    static const uint8_t adc[] = { 0x69, 0x00, 0xEA };
    static const uint8_t clv[] = { 0xB8, 0xEA };
    static const uint8_t plp[] = { 0x28, 0xEA };
    static const uint8_t rra[] = { 0x67, 0x10, 0xEA }; /* five cycles, the last two write */

    TEST_ASSERT_TRUE(so_in_tick(nop, sizeof nop, 1));
    TEST_ASSERT_TRUE(so_in_tick(nop, sizeof nop, 2));
    /* ADC and CLV also win over an edge in the fetch that follows, and no longer. */
    TEST_ASSERT_TRUE(so_in_tick(adc, sizeof adc, 1));
    TEST_ASSERT_FALSE(so_in_tick(adc, sizeof adc, 2));
    TEST_ASSERT_FALSE(so_in_tick(adc, sizeof adc, 3));
    TEST_ASSERT_TRUE(so_in_tick(adc, sizeof adc, 4));
    TEST_ASSERT_FALSE(so_in_tick(clv, sizeof clv, 2));
    TEST_ASSERT_FALSE(so_in_tick(clv, sizeof clv, 3));
    /* PLP wins only in the cycle of its write. */
    TEST_ASSERT_FALSE(so_in_tick(plp, sizeof plp, 4));
    TEST_ASSERT_TRUE(so_in_tick(plp, sizeof plp, 5));
    /* RRA also loses an edge in its first write cycle. */
    TEST_ASSERT_TRUE(so_in_tick(rra, sizeof rra, 3));
    TEST_ASSERT_FALSE(so_in_tick(rra, sizeof rra, 4));
    TEST_ASSERT_FALSE(so_in_tick(rra, sizeof rra, 5));
}

/* RDY holding the fetch after ADC lets an edge in from the second held cycle; CLV keeps winning. */
static void test_so_while_rdy_holds_the_next_fetch(void) {
    static const uint8_t opcodes[] = { 0x69, 0xB8 };

    for (size_t i = 0; i < sizeof opcodes; i++) {
        const uint8_t program[] = { opcodes[i], 0x00 };

        harness_start();
        load_program(PROGRAM, program, sizeof program);
        m6502_tick(cpu);
        m6502_tick(cpu);
        m6502_set_rdy_hold(cpu, true);
        m6502_tick(cpu);
        m6502_set_overflow(cpu);
        TEST_ASSERT_FALSE((regs().p & M6502_FLAG_V) != 0);
        m6502_tick(cpu);
        m6502_set_overflow(cpu);
        TEST_ASSERT_EQUAL(opcodes[i] == 0x69, (regs().p & M6502_FLAG_V) != 0);
    }
}

/* The interrupted ADC is long done: its rule must not reach the handler's first fetch. */
static void test_so_after_an_interrupt_entry(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0x69);
    poke(PROGRAM + 1, 0x00);
    m6502_set_irq(cpu, true);
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(7, step());
    m6502_tick(cpu);
    m6502_set_overflow(cpu);
    TEST_ASSERT_TRUE((regs().p & M6502_FLAG_V) != 0);
}

static void run_at(unsigned pc, const uint8_t* program, unsigned length, int instructions) {
    M6502State state = regs();

    load_program(pc, program, length);
    state.pc = (uint16_t)pc;
    set_regs(&state);
    for (int i = 0; i < instructions; i++) {
        (void)step();
    }
}

/* There is no 6510 port: $0000 and $0001 are plain memory. */
static void test_addresses_0_and_1_are_ram(void) {
    static const uint8_t program[] = { 0xA9, 0x5A, 0x85, 0x01, 0xA5, 0x01 };

    harness_start();
    run_at(PROGRAM, program, sizeof program, 3);
    TEST_ASSERT_EQUAL_HEX8(0x5A, peek_ram(1));
    TEST_ASSERT_EQUAL_HEX8(0x5A, regs().a);
}

/* ---- disassembly and trace ---- */

static void test_disassembly(void) {
    static const struct {
        uint8_t bytes[3];
        const char* text;
        unsigned length;
    } cases[] = {
        { { 0xA9, 0x42, 0 }, "LDA #$42", 2 },       { { 0x0A, 0, 0 }, "ASL A", 1 },
        { { 0xB6, 0x10, 0 }, "LDX $10,Y", 2 },      { { 0xBD, 0x34, 0x12 }, "LDA $1234,X", 3 },
        { { 0x6C, 0xFC, 0xFF }, "JMP ($FFFC)", 3 }, { { 0x81, 0x20, 0 }, "STA ($20,X)", 2 },
        { { 0xB1, 0x20, 0 }, "LDA ($20),Y", 2 },    { { 0xD0, 0xFE, 0 }, "BNE $1000", 2 },
        { { 0xA7, 0x10, 0 }, "*LAX $10", 2 },       { { 0xEB, 0x01, 0 }, "*SBC #$01", 2 },
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char text[20];
        TEST_ASSERT_EQUAL_UINT(cases[i].length,
                               m6502_disassemble(cases[i].bytes, 0x1000, text, sizeof text));
        TEST_ASSERT_EQUAL_STRING(cases[i].text, text);
    }
}

static void test_trace_of_a_loop(void) {
    /* LDX #$02 : loop DEX : BNE loop : STX $10 */
    static const uint8_t program[] = { 0xA2, 0x02, 0xCA, 0xD0, 0xFD, 0x86, 0x10 };
    static const char* const expected[] = {
        "0200  A2 02     LDX #$02     A:00 X:00 Y:00 SP:FD P:20 CYC:7",
        "0202  CA        DEX          A:00 X:02 Y:00 SP:FD P:20 CYC:9",
        "0203  D0 FD     BNE $0202    A:00 X:01 Y:00 SP:FD P:20 CYC:11",
        "0202  CA        DEX          A:00 X:01 Y:00 SP:FD P:20 CYC:14",
        "0203  D0 FD     BNE $0202    A:00 X:00 Y:00 SP:FD P:22 CYC:16",
        "0205  86 10     STX $10      A:00 X:00 Y:00 SP:FD P:22 CYC:18",
    };

    harness_start();
    load_program(PROGRAM, program, sizeof program);
    for (size_t i = 0; i < sizeof expected / sizeof expected[0]; i++) {
        char line[96];
        bus_log_count = 0;
        m6502_trace(cpu, line, sizeof line);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0, bus_log_count, "tracing must use debug reads");
        TEST_ASSERT_EQUAL_STRING(expected[i], line);
        (void)step();
    }
}

void run_behavior_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_decimal_adc_and_sbc);
    RUN_TEST(test_reset_sequence);
    RUN_TEST(test_irq);
    RUN_TEST(test_irq_is_masked_by_i);
    RUN_TEST(test_cli_sei_and_plp_take_effect_one_instruction_late);
    RUN_TEST(test_rti_unmasks_immediately);
    RUN_TEST(test_nmi_is_edge_triggered_and_ignores_i);
    RUN_TEST(test_nmi_wins_over_irq);
    RUN_TEST(test_nmi_hijacks_brk);
    RUN_TEST(test_nmi_late_in_a_sequence_waits_one_instruction);
    RUN_TEST(test_taken_branch_delays_a_late_irq);
    RUN_TEST(test_taken_branch_delays_a_late_nmi);
    RUN_TEST(test_page_crossing_branch_keeps_its_first_poll);
    RUN_TEST(test_late_nmi_edges_can_be_lost);
    RUN_TEST(test_held_last_cycle_lets_a_late_nmi_in_first);
    RUN_TEST(test_held_cycle_does_not_cancel_a_seen_irq);
    RUN_TEST(test_rdy_hold_lets_the_page_fix_happen);
    RUN_TEST(test_dummy_accesses);
    RUN_TEST(test_cycle_counter_and_boundaries);
    RUN_TEST(test_rdy_stops_reads_and_never_writes);
    RUN_TEST(test_irq_arriving_while_held_is_taken_after_the_instruction);
    RUN_TEST(test_cli_and_sei_change_i_while_held);
    RUN_TEST(test_asserted_nmi_does_not_retrigger);
    RUN_TEST(test_nmi_edge_early_in_reset_is_dropped);
    RUN_TEST(test_every_opcode_value_is_defined);
    RUN_TEST(test_high_byte_stores);
    RUN_TEST(test_ane_and_lxa);
    RUN_TEST(test_jam_stays_jammed_until_reset);
    RUN_TEST(test_so_loses_to_an_instruction_that_writes_v);
    RUN_TEST(test_so_while_rdy_holds_the_next_fetch);
    RUN_TEST(test_so_after_an_interrupt_entry);
    RUN_TEST(test_addresses_0_and_1_are_ram);
    RUN_TEST(test_disassembly);
    RUN_TEST(test_trace_of_a_loop);
    harness_stop();
}
