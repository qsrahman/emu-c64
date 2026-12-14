/* Decimal mode, interrupts, bus sequences, undocumented opcodes, processor port, trace. */
#include <stdio.h>
#include <string.h>

#include "cpu/opcodes.h"
#include "cpu_harness.h"
#include "suites.h"
#include "unity.h"

/* ---- decimal mode ---- */

static void test_decimal_adc_and_sbc(void) {
    /* {opcode, a, operand, p before, a after, p after} */
    static const C64Byte cases[][6] = {
        { 0x69, 0x09, 0x01, 0x28, 0x10, 0x28 }, { 0x69, 0x19, 0x28, 0x29, 0x48, 0x28 },
        { 0x69, 0x99, 0x01, 0x28, 0x00, 0xA9 }, /* NMOS: Z clear and N set despite result 00 */
        { 0x69, 0x79, 0x00, 0x29, 0x80, 0xE8 }, /* N and V from the half-adjusted sum */
        { 0xE9, 0x10, 0x01, 0x29, 0x09, 0x29 }, { 0xE9, 0x00, 0x01, 0x29, 0x99, 0xA8 },
        { 0xE9, 0x50, 0x50, 0x29, 0x00, 0x2B },
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const C64CpuState before = { PROGRAM, cases[i][1], 0, 0, 0xFD, cases[i][3] };
        char label[16];

        (void)snprintf(label, sizeof label, "case %u", (unsigned)i);
        harness_start(PLAIN_6502);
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
static void interrupt_setup(C64Byte p) {
    C64CpuState state = { .pc = PROGRAM, .sp = 0xFD };

    harness_start(PLAIN_6502);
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
    const C64CpuState before = { PROGRAM, 0x11, 0x22, 0x33, 0x00, 0xE9 };
    C64CpuState after;

    harness_start(WITH_PORT);
    poke(0xFFFC, 0x34);
    poke(0xFFFD, 0x12);
    poke(PROGRAM, 0xEA);
    set_regs(&before);
    c64_port_set_inputs(port, 0x00);
    c64_cpu_tick(cpu); /* reset must abandon an instruction in progress */
    c64_cpu_reset(cpu);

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
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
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
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT(2, step());
    }
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 4, regs().pc);
}

static void test_cli_sei_and_plp_take_effect_one_instruction_late(void) {
    interrupt_setup(0x24);
    poke(PROGRAM, 0x58); /* CLI */
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
    (void)step();
    (void)step(); /* one more instruction runs */
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 2, regs().pc);
    TEST_ASSERT_EQUAL_UINT(7, step());

    interrupt_setup(0x20);
    poke(PROGRAM, 0x78); /* SEI */
    c64_cpu_tick(cpu);
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true); /* arrives during SEI's last cycle: not polled */
    c64_cpu_tick(cpu);
    TEST_ASSERT_EQUAL_UINT(2, step());

    interrupt_setup(0x20);
    poke(PROGRAM, 0x78);
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL,
                    true); /* asserted before SEI polls: still taken after it */
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX8(0x24, peek_ram(0x01FB)); /* with I already set */

    interrupt_setup(0x24);
    poke(PROGRAM, 0x28); /* PLP */
    poke(0x01FE, 0x20);  /* pulls I clear */
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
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
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
    (void)step();
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 3, regs().pc);
    TEST_ASSERT_EQUAL_UINT(7, step());
}

static void test_nmi_is_edge_triggered_and_ignores_i(void) {
    interrupt_setup(0x24);
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT(2, step()); /* held low: no second NMI */
    }
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, false);
    (void)step();
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());
}

static void test_nmi_wins_over_irq(void) {
    interrupt_setup(0x20);
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
    (void)step();
    (void)step();
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
}

static void test_nmi_hijacks_brk(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0x00);
    c64_cpu_tick(cpu);
    c64_cpu_tick(cpu);
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
    (void)step(); /* the rest of BRK */
    TEST_ASSERT_EQUAL_HEX16(0x0500, regs().pc);
    TEST_ASSERT_EQUAL_HEX8(0x30, peek_ram(0x01FB)); /* B still set */
}

/* Reset, BRK, IRQ and NMI do not poll, so an NMI arriving after the vector is chosen waits for
 * the first instruction of the handler. */
static void expect_one_handler_instruction_before_nmi(C64Word handler) {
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
                c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
            }
            c64_cpu_tick(cpu);
        }
        expect_one_handler_instruction_before_nmi(0x0400);

        interrupt_setup(0x20);
        c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true);
        (void)step(); /* the NOP that polls the IRQ */
        for (int i = 1; i <= 7; i++) {
            if (i == cycle) {
                c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
            }
            c64_cpu_tick(cpu);
        }
        expect_one_handler_instruction_before_nmi(0x0400);
    }

    interrupt_setup(0x20);
    poke(0xFFFC, 0x00);
    poke(0xFFFD, 0x04);
    c64_cpu_reset(cpu);
    c64_cpu_tick(cpu);
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
    (void)step(); /* the rest of reset */
    expect_one_handler_instruction_before_nmi(0x0400);
}

static void test_taken_branch_delays_a_late_irq(void) {
    interrupt_setup(0x20);
    poke(PROGRAM, 0xD0); /* BNE +0, taken */
    poke(PROGRAM + 1, 0x00);
    c64_cpu_tick(cpu);
    c64_cpu_set_irq(cpu, C64_LINE_EXTERNAL, true); /* during the operand fetch */
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(2, step()); /* one more instruction, unlike after other opcodes */
    TEST_ASSERT_EQUAL_UINT(7, step());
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
    static const C64Byte rmw[] = { 0xEE, 0x00, 0x30 };  /* INC $3000 */
    static const C64Byte load[] = { 0xBD, 0xFF, 0x30 }; /* LDA $30FF,X */
    const C64CpuState x_is_1 = { PROGRAM, 0, 1, 0, 0xFD, 0x20 };

    harness_start(PLAIN_6502);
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

    harness_start(PLAIN_6502);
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
    harness_start(PLAIN_6502);
    TEST_ASSERT_EQUAL_UINT64(7, c64_cpu_cycles(cpu));
    poke(PROGRAM, 0xEA);
    TEST_ASSERT_TRUE(c64_cpu_at_boundary(cpu));
    c64_cpu_tick(cpu);
    TEST_ASSERT_FALSE(c64_cpu_at_boundary(cpu));
    c64_cpu_tick(cpu);
    TEST_ASSERT_TRUE(c64_cpu_at_boundary(cpu));
    TEST_ASSERT_EQUAL_UINT64(9, c64_cpu_cycles(cpu));
}

/* ---- RDY and line sources ---- */

/* Runs one instruction with RDY held before every cycle it can stop. Returns the accesses. */
static unsigned run_stalling(BusAccess* out, unsigned capacity) {
    unsigned count = 0;

    do {
        bus_log_count = 0;
        c64_cpu_set_rdy_hold(cpu, C64_LINE_VIC, true);
        c64_cpu_tick(cpu);
        if (bus_log_count != 0) {
            TEST_ASSERT_TRUE_MESSAGE(bus_log[0].write, "a read got through while RDY was low");
        } else {
            c64_cpu_set_rdy_hold(cpu, C64_LINE_VIC, false);
            c64_cpu_tick(cpu);
            TEST_ASSERT_EQUAL_UINT(1, bus_log_count);
            TEST_ASSERT_FALSE_MESSAGE(bus_log[0].write, "a write was delayed by RDY");
        }
        TEST_ASSERT_TRUE(count < capacity);
        out[count++] = bus_log[0];
    } while (!c64_cpu_at_boundary(cpu) && !c64_cpu_is_jammed(cpu));
    c64_cpu_set_rdy_hold(cpu, C64_LINE_VIC, false);
    return count;
}

static void test_rdy_stops_reads_and_never_writes(void) {
    for (unsigned value = 0; value < 256; value++) {
        const C64CpuState state = { PROGRAM, 0x35, 0x81, 0xF0, 0xF0, 0x20 };
        BusAccess normal[8];
        BusAccess stalled[8];
        unsigned normal_count;

        for (int pass = 0; pass < 2; pass++) {
            harness_start(PLAIN_6502);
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
        const C64Mnemonic mnemonic = c64_opcode((C64Byte)value).mnemonic;
        if (mnemonic >= C64_OP_SHA && mnemonic <= C64_OP_TAS) {
            continue;
        }
        for (unsigned i = 0; i < normal_count; i++) {
            TEST_ASSERT_EQUAL_HEX16(normal[i].address, stalled[i].address);
            TEST_ASSERT_EQUAL_HEX8(normal[i].value, stalled[i].value);
        }
    }
}

static void test_line_sources_are_independent(void) {
    interrupt_setup(0x20);
    c64_cpu_set_irq(cpu, C64_LINE_VIC, true);
    c64_cpu_set_irq(cpu, C64_LINE_CIA1, true);
    c64_cpu_set_irq(cpu, C64_LINE_VIC, false); /* CIA 1 still holds the line */
    (void)step();
    TEST_ASSERT_EQUAL_UINT(7, step());

    interrupt_setup(0x20);
    c64_cpu_set_nmi(cpu, C64_LINE_CIA2, true);
    (void)step();
    (void)step();                                 /* the NMI sequence */
    c64_cpu_set_nmi(cpu, C64_LINE_RESTORE, true); /* the line is already low: no new edge */
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_UINT(2, step());
}

/* ---- all 256 opcodes ---- */

static void test_every_opcode_value_is_defined(void) {
    for (unsigned value = 0; value < 256; value++) {
        const C64CpuState state = { PROGRAM, 0xFF, 0xFF, 0xFF, 0x00, 0xEF };
        harness_start(WITH_PORT);
        poke(PROGRAM, value);
        poke(PROGRAM + 1, 0xFF);
        poke(PROGRAM + 2, 0xFF);
        set_regs(&state);
        TEST_ASSERT_TRUE(step() <= 8);
        TEST_ASSERT_EQUAL(c64_opcode(value & 0xFF).mnemonic == C64_OP_JAM, c64_cpu_is_jammed(cpu));
    }
}

/* Runs one instruction at PROGRAM with a two-byte operand. With hold, RDY is held over the cycle
 * before the write, the dummy read at the indexed address. */
static void run_store(C64Byte opcode, C64Word operand, const C64CpuState* before, unsigned hold) {
    harness_start(PLAIN_6502);
    poke(PROGRAM, opcode);
    poke(PROGRAM + 1, (C64Byte)operand);
    poke(PROGRAM + 2, (C64Byte)(operand >> 8));
    set_regs(before);
    for (unsigned i = 0; i < 3; i++) {
        c64_cpu_tick(cpu);
    }
    c64_cpu_set_rdy_hold(cpu, C64_LINE_VIC, true);
    for (unsigned i = 0; i < hold; i++) {
        c64_cpu_tick(cpu);
    }
    c64_cpu_set_rdy_hold(cpu, C64_LINE_VIC, false);
    c64_cpu_tick(cpu);
    c64_cpu_tick(cpu);
}

static void test_high_byte_stores(void) {
    /* A, X, Y, SP */
    const C64CpuState before = { PROGRAM, 0xFF, 0x5F, 0x10, 0xFD, 0x20 };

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
}

static void test_ane_and_lxa(void) {
    const C64CpuState before = { PROGRAM, 0x11, 0xF7, 0x00, 0xFD, 0x20 };

    harness_start(PLAIN_6502);
    poke(PROGRAM, 0x8B); /* ANE #: (A | $EE) & X & operand */
    poke(PROGRAM + 1, 0x7F);
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(2, step());
    TEST_ASSERT_EQUAL_HEX8(0x77, regs().a);

    harness_start(PLAIN_6502);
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
    TEST_ASSERT_TRUE(c64_cpu_is_jammed(cpu));
    c64_cpu_set_nmi(cpu, C64_LINE_EXTERNAL, true);
    for (int i = 0; i < 20; i++) {
        TEST_ASSERT_EQUAL_UINT(1, step());
        TEST_ASSERT_EQUAL_HEX16(0xFFFF, bus_log[0].address);
    }
    c64_cpu_reset(cpu);
    TEST_ASSERT_FALSE(c64_cpu_is_jammed(cpu));
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
}

/* ---- processor port ---- */

static void run_at(unsigned pc, const C64Byte* program, unsigned length, int instructions) {
    C64CpuState state = regs();

    load_program(pc, program, length);
    state.pc = (C64Word)pc;
    set_regs(&state);
    for (int i = 0; i < instructions; i++) {
        (void)step();
    }
}

static void test_processor_port(void) {
    /* LDA #$2F : STA $00 : LDA #$37 : STA $01 : LDA $01 */
    static const C64Byte setup[] = { 0xA9, 0x2F, 0x85, 0x00, 0xA9, 0x37, 0x85, 0x01, 0xA5, 0x01 };
    static const C64Byte read_port[] = { 0xA5, 0x01 };
    static const C64Byte read_direction[] = { 0xA5, 0x00 };

    harness_start(WITH_PORT);
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_port_pins(port)); /* all inputs after reset */
    run_at(PROGRAM, setup, sizeof setup, 5);
    TEST_ASSERT_EQUAL_HEX8(0xF7, regs().a); /* outputs from the latch, inputs high */
    TEST_ASSERT_EQUAL_HEX8(0xF7, c64_port_pins(port));
    TEST_ASSERT_EQUAL_HEX8(0x00, peek_ram(0)); /* the port is not backed by RAM */
    TEST_ASSERT_EQUAL_HEX8(0x00, peek_ram(1));

    c64_port_set_inputs(port, 0x00);
    run_at(PROGRAM, read_port, sizeof read_port, 1);
    TEST_ASSERT_EQUAL_HEX8(0x27, regs().a); /* $37 & $2F: input pins now read low */
    run_at(PROGRAM, read_direction, sizeof read_direction, 1);
    TEST_ASSERT_EQUAL_HEX8(0x2F, regs().a);

    c64_port_reset(port); /* all inputs again, which are low here */
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_port_pins(port));
}

static void test_plain_6502_has_no_port(void) {
    static const C64Byte program[] = { 0xA9, 0x5A, 0x85, 0x01, 0xA5, 0x01 };

    harness_start(PLAIN_6502);
    run_at(PROGRAM, program, sizeof program, 3);
    TEST_ASSERT_EQUAL_HEX8(0x5A, peek_ram(1));
    TEST_ASSERT_EQUAL_HEX8(0x5A, regs().a);
}

/* The port works against any bus, with no CPU. */
static void test_port_alone_forwards_other_addresses(void) {
    C64Error error = { 0 };
    C64Bus ram_bus;
    C64Bus bus;
    C64Port* alone;

    harness_start(PLAIN_6502);
    ram_bus = c64_ram_bus(ram);
    alone = c64_port_create(&ram_bus, &error);
    TEST_ASSERT_NOT_NULL(alone);
    bus = c64_port_bus(alone);

    bus.write(bus.context, 0x0002, 0x42, C64_BUS_CPU);
    bus.write(bus.context, 0x0000, 0xFF, C64_BUS_CPU);
    bus.write(bus.context, 0x0001, 0x35, C64_BUS_CPU);
    TEST_ASSERT_EQUAL_HEX8(0x42, peek_ram(2));
    TEST_ASSERT_EQUAL_HEX8(0x00, peek_ram(1));
    TEST_ASSERT_EQUAL_HEX8(0x42, bus.read(bus.context, 0x0002, C64_BUS_DEBUG));
    TEST_ASSERT_EQUAL_HEX8(0x35, bus.read(bus.context, 0x0001, C64_BUS_DEBUG));
    c64_port_destroy(alone);
    c64_port_destroy(NULL);
    TEST_ASSERT_NULL(c64_port_create(NULL, &error));
}

/* ---- memory ---- */

static void test_ram_boundaries(void) {
    static const C64Byte data[] = { 1, 2 };
    C64Error error = { 0 };

    harness_start(PLAIN_6502);
    c64_ram_write(ram, 0x0000, 0xAA);
    c64_ram_write(ram, 0xFFFF, 0xBB);
    TEST_ASSERT_EQUAL_HEX8(0xAA, c64_ram_read(ram, 0x0000));
    TEST_ASSERT_EQUAL_HEX8(0xBB, c64_ram_read(ram, 0xFFFF));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_ram_load(ram, 0xFFFE, data, 2, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_ram_load(ram, 0xFFFF, data, 2, &error));
    TEST_ASSERT_EQUAL_HEX8(2, c64_ram_read(ram, 0xFFFF)); /* the failed load wrote nothing */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_ram_load(ram, 0, NULL, 1, &error));
    TEST_ASSERT_NULL(c64_cpu_create(NULL, &error));
}

/* ---- disassembly and trace ---- */

static void test_disassembly(void) {
    static const struct {
        C64Byte bytes[3];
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
                               c64_disassemble(cases[i].bytes, 0x1000, text, sizeof text));
        TEST_ASSERT_EQUAL_STRING(cases[i].text, text);
    }
}

static void test_trace_of_a_loop(void) {
    /* LDX #$02 : loop DEX : BNE loop : STX $10 */
    static const C64Byte program[] = { 0xA2, 0x02, 0xCA, 0xD0, 0xFD, 0x86, 0x10 };
    static const char* const expected[] = {
        "0200  A2 02     LDX #$02     A:00 X:00 Y:00 SP:FD P:20 CYC:7",
        "0202  CA        DEX          A:00 X:02 Y:00 SP:FD P:20 CYC:9",
        "0203  D0 FD     BNE $0202    A:00 X:01 Y:00 SP:FD P:20 CYC:11",
        "0202  CA        DEX          A:00 X:01 Y:00 SP:FD P:20 CYC:14",
        "0203  D0 FD     BNE $0202    A:00 X:00 Y:00 SP:FD P:22 CYC:16",
        "0205  86 10     STX $10      A:00 X:00 Y:00 SP:FD P:22 CYC:18",
    };

    harness_start(PLAIN_6502);
    load_program(PROGRAM, program, sizeof program);
    for (size_t i = 0; i < sizeof expected / sizeof expected[0]; i++) {
        char line[96];
        bus_log_count = 0;
        c64_cpu_trace(cpu, line, sizeof line);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0, bus_log_count, "tracing must use debug reads");
        TEST_ASSERT_EQUAL_STRING(expected[i], line);
        (void)step();
    }
}

void run_cpu_behavior_tests(void) {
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
    RUN_TEST(test_dummy_accesses);
    RUN_TEST(test_cycle_counter_and_boundaries);
    RUN_TEST(test_rdy_stops_reads_and_never_writes);
    RUN_TEST(test_line_sources_are_independent);
    RUN_TEST(test_every_opcode_value_is_defined);
    RUN_TEST(test_high_byte_stores);
    RUN_TEST(test_ane_and_lxa);
    RUN_TEST(test_jam_stays_jammed_until_reset);
    RUN_TEST(test_processor_port);
    RUN_TEST(test_plain_6502_has_no_port);
    RUN_TEST(test_port_alone_forwards_other_addresses);
    RUN_TEST(test_ram_boundaries);
    RUN_TEST(test_disassembly);
    RUN_TEST(test_trace_of_a_loop);
    harness_stop();
}
