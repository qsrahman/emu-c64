/* Every official opcode, with expected results and cycle counts written by hand. */
#include <stdio.h>

#include "cpu/opcodes.h"
#include "cpu_harness.h"
#include "suites.h"
#include "unity.h"

typedef enum Mode { IMM, ZP, ZPX, ZPY, ABS, ABX, ABY, IZX, IZY, ACC } Mode;

typedef struct Form {
    C64Byte opcode;
    Mode mode;
    unsigned cycles;
    unsigned page_cross_extra;
} Form;

typedef struct Registers {
    C64Byte a, x, y, m, p;
} Registers;

/* One instruction: the same inputs and expected outputs for all of its addressing modes. */
typedef struct Operation {
    const char* name;
    Registers in;
    Registers out;
    Form forms[8];
    unsigned form_count;
} Operation;

#define ALU_FORMS(imm, zp, zpx, abs_, abx, aby, izx, izy)                               \
    { { imm, IMM, 2, 0 }, { zp, ZP, 3, 0 },   { zpx, ZPX, 4, 0 }, { abs_, ABS, 4, 0 },  \
      { abx, ABX, 4, 1 }, { aby, ABY, 4, 1 }, { izx, IZX, 6, 0 }, { izy, IZY, 5, 1 } }, \
        8
#define SHIFT_FORMS(acc, zp, zpx, abs_, abx) \
    { { acc, ACC, 2, 0 },                    \
      { zp, ZP, 5, 0 },                      \
      { zpx, ZPX, 6, 0 },                    \
      { abs_, ABS, 6, 0 },                   \
      { abx, ABX, 7, 0 } },                  \
        5

/* Registers are {a, x, y, memory, p}. */
static const Operation operations[] = {
    { "ADC",
      { 0x50, 3, 3, 0x50, 0x20 },
      { 0xA0, 3, 3, 0x50, 0xE0 },
      ALU_FORMS(0x69, 0x65, 0x75, 0x6D, 0x7D, 0x79, 0x61, 0x71) },
    { "SBC",
      { 0x50, 3, 3, 0xB0, 0x21 },
      { 0xA0, 3, 3, 0xB0, 0xE0 },
      ALU_FORMS(0xE9, 0xE5, 0xF5, 0xED, 0xFD, 0xF9, 0xE1, 0xF1) },
    { "AND",
      { 0xF0, 3, 3, 0xCC, 0x20 },
      { 0xC0, 3, 3, 0xCC, 0xA0 },
      ALU_FORMS(0x29, 0x25, 0x35, 0x2D, 0x3D, 0x39, 0x21, 0x31) },
    { "ORA",
      { 0x0F, 3, 3, 0x80, 0x20 },
      { 0x8F, 3, 3, 0x80, 0xA0 },
      ALU_FORMS(0x09, 0x05, 0x15, 0x0D, 0x1D, 0x19, 0x01, 0x11) },
    { "EOR",
      { 0xFF, 3, 3, 0xFF, 0x20 },
      { 0x00, 3, 3, 0xFF, 0x22 },
      ALU_FORMS(0x49, 0x45, 0x55, 0x4D, 0x5D, 0x59, 0x41, 0x51) },
    { "CMP",
      { 0x40, 3, 3, 0x40, 0x20 },
      { 0x40, 3, 3, 0x40, 0x23 },
      ALU_FORMS(0xC9, 0xC5, 0xD5, 0xCD, 0xDD, 0xD9, 0xC1, 0xD1) },
    { "LDA",
      { 0x00, 3, 3, 0x80, 0x20 },
      { 0x80, 3, 3, 0x80, 0xA0 },
      ALU_FORMS(0xA9, 0xA5, 0xB5, 0xAD, 0xBD, 0xB9, 0xA1, 0xB1) },
    { "STA",
      { 0x5A, 3, 3, 0x00, 0xE3 },
      { 0x5A, 3, 3, 0x5A, 0xE3 },
      { { 0x85, ZP, 3, 0 },
        { 0x95, ZPX, 4, 0 },
        { 0x8D, ABS, 4, 0 },
        { 0x9D, ABX, 5, 0 },
        { 0x99, ABY, 5, 0 },
        { 0x81, IZX, 6, 0 },
        { 0x91, IZY, 6, 0 } },
      7 },
    { "LDX",
      { 1, 0x55, 3, 0x00, 0x20 },
      { 1, 0x00, 3, 0x00, 0x22 },
      { { 0xA2, IMM, 2, 0 },
        { 0xA6, ZP, 3, 0 },
        { 0xB6, ZPY, 4, 0 },
        { 0xAE, ABS, 4, 0 },
        { 0xBE, ABY, 4, 1 } },
      5 },
    { "LDY",
      { 1, 3, 0x55, 0x7F, 0x22 },
      { 1, 3, 0x7F, 0x7F, 0x20 },
      { { 0xA0, IMM, 2, 0 },
        { 0xA4, ZP, 3, 0 },
        { 0xB4, ZPX, 4, 0 },
        { 0xAC, ABS, 4, 0 },
        { 0xBC, ABX, 4, 1 } },
      5 },
    { "STX",
      { 1, 0x6B, 3, 0x00, 0xE3 },
      { 1, 0x6B, 3, 0x6B, 0xE3 },
      { { 0x86, ZP, 3, 0 }, { 0x96, ZPY, 4, 0 }, { 0x8E, ABS, 4, 0 } },
      3 },
    { "STY",
      { 1, 3, 0x7C, 0x00, 0xE3 },
      { 1, 3, 0x7C, 0x7C, 0xE3 },
      { { 0x84, ZP, 3, 0 }, { 0x94, ZPX, 4, 0 }, { 0x8C, ABS, 4, 0 } },
      3 },
    { "BIT",
      { 0x01, 3, 3, 0xC0, 0x20 },
      { 0x01, 3, 3, 0xC0, 0xE2 },
      { { 0x24, ZP, 3, 0 }, { 0x2C, ABS, 4, 0 } },
      2 },
    { "CPX",
      { 1, 0x10, 3, 0x20, 0x21 },
      { 1, 0x10, 3, 0x20, 0xA0 },
      { { 0xE0, IMM, 2, 0 }, { 0xE4, ZP, 3, 0 }, { 0xEC, ABS, 4, 0 } },
      3 },
    { "CPY",
      { 1, 3, 0x80, 0x01, 0x20 },
      { 1, 3, 0x80, 0x01, 0x21 },
      { { 0xC0, IMM, 2, 0 }, { 0xC4, ZP, 3, 0 }, { 0xCC, ABS, 4, 0 } },
      3 },
    { "ASL",
      { 0, 3, 3, 0x81, 0x20 },
      { 0, 3, 3, 0x02, 0x21 },
      SHIFT_FORMS(0x0A, 0x06, 0x16, 0x0E, 0x1E) },
    { "LSR",
      { 0, 3, 3, 0x01, 0x20 },
      { 0, 3, 3, 0x00, 0x23 },
      SHIFT_FORMS(0x4A, 0x46, 0x56, 0x4E, 0x5E) },
    { "ROL",
      { 0, 3, 3, 0x80, 0x21 },
      { 0, 3, 3, 0x01, 0x21 },
      SHIFT_FORMS(0x2A, 0x26, 0x36, 0x2E, 0x3E) },
    { "ROR",
      { 0, 3, 3, 0x01, 0x21 },
      { 0, 3, 3, 0x80, 0xA1 },
      SHIFT_FORMS(0x6A, 0x66, 0x76, 0x6E, 0x7E) },
    { "INC",
      { 0, 3, 3, 0xFF, 0x20 },
      { 0, 3, 3, 0x00, 0x22 },
      { { 0xE6, ZP, 5, 0 }, { 0xF6, ZPX, 6, 0 }, { 0xEE, ABS, 6, 0 }, { 0xFE, ABX, 7, 0 } },
      4 },
    { "DEC",
      { 0, 3, 3, 0x00, 0x20 },
      { 0, 3, 3, 0xFF, 0xA0 },
      { { 0xC6, ZP, 5, 0 }, { 0xD6, ZPX, 6, 0 }, { 0xCE, ABS, 6, 0 }, { 0xDE, ABX, 7, 0 } },
      4 },
};

/* Places the operand so the mode resolves to it. Zero page indexing wraps. Returns where. */
static unsigned place_operand(const Form* form, const Registers* in, bool cross) {
    const unsigned base = cross ? 0x34FF : 0x3400;
    unsigned target = 0x0040;
    unsigned bytes[2] = { 0x40, 0 };

    switch (form->mode) {
        case IMM:
            target = PROGRAM + 1;
            bytes[0] = in->m;
            break;
        case ZP:
            break;
        case ZPX:
            bytes[0] = (0x40u - in->x) & 0xFF;
            break;
        case ZPY:
            bytes[0] = (0x40u - in->y) & 0xFF;
            break;
        case ABS:
            target = 0x3456;
            bytes[0] = 0x56;
            bytes[1] = 0x34;
            break;
        case ABX:
        case ABY:
            target = base + (form->mode == ABX ? in->x : in->y);
            bytes[0] = base & 0xFF;
            bytes[1] = base >> 8;
            break;
        case IZX:
            target = 0x3456;
            bytes[0] = (0x80u - in->x) & 0xFF;
            poke(0x80, 0x56);
            poke(0x81, 0x34);
            break;
        case IZY:
            target = base + in->y;
            bytes[0] = 0x80;
            poke(0x80, base & 0xFF);
            poke(0x81, base >> 8);
            break;
        case ACC:
            break;
    }
    poke(PROGRAM + 1, bytes[0]);
    poke(PROGRAM + 2, bytes[1]);
    if (form->mode != ACC) {
        poke(target, in->m);
    }
    return target;
}

static void run_form(const Operation* op, const Form* form, bool cross) {
    C64CpuState state = { .pc = PROGRAM, .sp = 0xFD };
    char label[48];
    unsigned target;
    unsigned cycles;

    (void)snprintf(label, sizeof label, "%s $%02X%s", op->name, (unsigned)form->opcode,
                   cross ? " crossing a page" : "");
    harness_start(PLAIN_6502);
    poke(PROGRAM, form->opcode);
    target = place_operand(form, &op->in, cross);
    state.a = form->mode == ACC ? op->in.m : op->in.a;
    state.x = op->in.x;
    state.y = op->in.y;
    state.p = op->in.p;
    set_regs(&state);

    cycles = step();
    state = regs();

    TEST_ASSERT_EQUAL_UINT_MESSAGE(form->cycles + (cross ? form->page_cross_extra : 0), cycles,
                                   label);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(form->mode == ACC ? op->out.m : op->out.a, state.a, label);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(op->out.x, state.x, label);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(op->out.y, state.y, label);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(op->out.p, state.p, label);
    if (form->mode != ACC) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(op->out.m, peek_ram(target), label);
    }
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(PROGRAM + c64_opcode_length(form->opcode), state.pc, label);
    opcode_covered[form->opcode] = true;
}

static void test_memory_instructions_in_every_addressing_mode(void) {
    for (size_t i = 0; i < sizeof operations / sizeof operations[0]; i++) {
        for (unsigned f = 0; f < operations[i].form_count; f++) {
            const Form* form = &operations[i].forms[f];
            run_form(&operations[i], form, false);
            if (form->mode == ABX || form->mode == ABY || form->mode == IZY) {
                run_form(&operations[i], form, true);
            }
        }
    }
}

static void test_implied_instructions(void) {
    /* {opcode, before {a,x,y,sp,p}, after {a,x,y,sp,p}} */
    static const struct {
        C64Byte opcode;
        C64Byte before[5];
        C64Byte after[5];
    } cases[] = {
        { 0xEA, { 1, 2, 3, 4, 0x20 }, { 1, 2, 3, 4, 0x20 } },          /* NOP */
        { 0x18, { 1, 2, 3, 4, 0x21 }, { 1, 2, 3, 4, 0x20 } },          /* CLC */
        { 0x38, { 1, 2, 3, 4, 0x20 }, { 1, 2, 3, 4, 0x21 } },          /* SEC */
        { 0x58, { 1, 2, 3, 4, 0x24 }, { 1, 2, 3, 4, 0x20 } },          /* CLI */
        { 0x78, { 1, 2, 3, 4, 0x20 }, { 1, 2, 3, 4, 0x24 } },          /* SEI */
        { 0xB8, { 1, 2, 3, 4, 0x60 }, { 1, 2, 3, 4, 0x20 } },          /* CLV */
        { 0xD8, { 1, 2, 3, 4, 0x28 }, { 1, 2, 3, 4, 0x20 } },          /* CLD */
        { 0xF8, { 1, 2, 3, 4, 0x20 }, { 1, 2, 3, 4, 0x28 } },          /* SED */
        { 0xAA, { 0x80, 2, 3, 4, 0x20 }, { 0x80, 0x80, 3, 4, 0xA0 } }, /* TAX */
        { 0xA8, { 0x00, 2, 3, 4, 0x20 }, { 0x00, 2, 0x00, 4, 0x22 } }, /* TAY */
        { 0x8A, { 1, 0x90, 3, 4, 0x20 }, { 0x90, 0x90, 3, 4, 0xA0 } }, /* TXA */
        { 0x98, { 1, 2, 0x00, 4, 0x20 }, { 0x00, 2, 0x00, 4, 0x22 } }, /* TYA */
        { 0xBA, { 1, 2, 3, 0xF0, 0x20 }, { 1, 0xF0, 3, 0xF0, 0xA0 } }, /* TSX */
        { 0x9A, { 1, 0x00, 3, 4, 0x20 }, { 1, 0x00, 3, 0x00, 0x20 } }, /* TXS sets no flags */
        { 0xE8, { 1, 0xFF, 3, 4, 0x20 }, { 1, 0x00, 3, 4, 0x22 } },    /* INX */
        { 0xC8, { 1, 2, 0x7F, 4, 0x20 }, { 1, 2, 0x80, 4, 0xA0 } },    /* INY */
        { 0xCA, { 1, 0x00, 3, 4, 0x20 }, { 1, 0xFF, 3, 4, 0xA0 } },    /* DEX */
        { 0x88, { 1, 2, 0x01, 4, 0x20 }, { 1, 2, 0x00, 4, 0x22 } },    /* DEY */
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const C64Byte* in = cases[i].before;
        const C64Byte* out = cases[i].after;
        const C64CpuState before = { PROGRAM, in[0], in[1], in[2], in[3], in[4] };
        char label[16];
        C64CpuState after;

        (void)snprintf(label, sizeof label, "$%02X", (unsigned)cases[i].opcode);
        harness_start(PLAIN_6502);
        poke(PROGRAM, cases[i].opcode);
        set_regs(&before);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(2, step(), label);
        after = regs();
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(out[0], after.a, label);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(out[1], after.x, label);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(out[2], after.y, label);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(out[3], after.sp, label);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(out[4], after.p, label);
        TEST_ASSERT_EQUAL_HEX16_MESSAGE(PROGRAM + 1, after.pc, label);
        opcode_covered[cases[i].opcode] = true;
    }
}

static void test_branches(void) {
    static const struct {
        C64Byte opcode;
        C64Byte taken_p;
        C64Byte not_taken_p;
    } branches[] = {
        { 0x10, 0x20, 0xA0 }, { 0x30, 0xA0, 0x20 }, { 0x50, 0x20, 0x60 }, { 0x70, 0x60, 0x20 },
        { 0x90, 0x20, 0x21 }, { 0xB0, 0x21, 0x20 }, { 0xD0, 0x20, 0x22 }, { 0xF0, 0x22, 0x20 },
    };
    /* {instruction address, offset, destination, cycles when taken} */
    static const unsigned targets[][4] = {
        { 0x0200, 0x10, 0x0212, 3 }, { 0x0200, 0xFE, 0x0200, 3 }, { 0x02F0, 0x20, 0x0312, 4 },
        { 0x0200, 0x80, 0x0182, 4 }, { 0xFFF0, 0x20, 0x0012, 4 },
    };

    for (size_t i = 0; i < sizeof branches / sizeof branches[0]; i++) {
        for (size_t t = 0; t < sizeof targets / sizeof targets[0]; t++) {
            for (int taken = 0; taken < 2; taken++) {
                C64CpuState state = { .sp = 0xFD };
                state.pc = (C64Word)targets[t][0];
                state.p = taken ? branches[i].taken_p : branches[i].not_taken_p;
                harness_start(PLAIN_6502);
                poke(targets[t][0], branches[i].opcode);
                poke(targets[t][0] + 1, targets[t][1]);
                set_regs(&state);
                TEST_ASSERT_EQUAL_UINT(taken ? targets[t][3] : 2, step());
                TEST_ASSERT_EQUAL_HEX16(taken ? targets[t][2] : (targets[t][0] + 2) & 0xFFFF,
                                        regs().pc);
            }
        }
        opcode_covered[branches[i].opcode] = true;
    }
}

static void test_jumps_and_subroutines(void) {
    static const C64Byte program[] = { 0x20, 0x00, 0x03 }; /* JSR $0300 */

    harness_start(PLAIN_6502);
    load_program(PROGRAM, program, sizeof program);
    poke(0x0300, 0x60); /* RTS */
    TEST_ASSERT_EQUAL_UINT(6, step());
    TEST_ASSERT_EQUAL_HEX16(0x0300, regs().pc);
    TEST_ASSERT_EQUAL_HEX8(0xFB, regs().sp);
    TEST_ASSERT_EQUAL_HEX8(0x02, peek_ram(0x01FD));
    TEST_ASSERT_EQUAL_HEX8(0x02, peek_ram(0x01FC)); /* address of JSR's last byte */
    TEST_ASSERT_EQUAL_UINT(6, step());
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 3, regs().pc);
    TEST_ASSERT_EQUAL_HEX8(0xFD, regs().sp);

    harness_start(PLAIN_6502);
    poke(PROGRAM, 0x4C); /* JMP $1234 */
    poke(PROGRAM + 1, 0x34);
    poke(PROGRAM + 2, 0x12);
    TEST_ASSERT_EQUAL_UINT(3, step());
    TEST_ASSERT_EQUAL_HEX16(0x1234, regs().pc);

    harness_start(PLAIN_6502);
    poke(PROGRAM, 0x6C); /* JMP ($10FF) takes its high byte from $1000, not $1100 */
    poke(PROGRAM + 1, 0xFF);
    poke(PROGRAM + 2, 0x10);
    poke(0x10FF, 0x78);
    poke(0x1000, 0x56);
    poke(0x1100, 0x99);
    TEST_ASSERT_EQUAL_UINT(5, step());
    TEST_ASSERT_EQUAL_HEX16(0x5678, regs().pc);
    opcode_covered[0x20] = opcode_covered[0x60] = true;
    opcode_covered[0x4C] = opcode_covered[0x6C] = true;
}

static void test_stack_instructions(void) {
    static const C64Byte program[] = { 0x48, 0x08, 0x68, 0x28 }; /* PHA PHP PLA PLP */
    const C64CpuState before = { PROGRAM, 0xC3, 0, 0, 0x01, 0x21 };

    harness_start(PLAIN_6502);
    load_program(PROGRAM, program, sizeof program);
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(3, step());
    TEST_ASSERT_EQUAL_UINT(3, step());
    TEST_ASSERT_EQUAL_HEX8(0xC3, peek_ram(0x0101));
    TEST_ASSERT_EQUAL_HEX8(0x31, peek_ram(0x0100)); /* PHP pushes B set */
    TEST_ASSERT_EQUAL_HEX8(0xFF, regs().sp);        /* wraps within page one */
    TEST_ASSERT_EQUAL_UINT(4, step());
    TEST_ASSERT_EQUAL_HEX8(0x31, regs().a);
    TEST_ASSERT_EQUAL_UINT(4, step());
    TEST_ASSERT_EQUAL_HEX8(0xE3, regs().p); /* $C3 with B dropped and U set */
    TEST_ASSERT_EQUAL_HEX8(0x01, regs().sp);
    opcode_covered[0x48] = opcode_covered[0x08] = true;
    opcode_covered[0x68] = opcode_covered[0x28] = true;
}

static void test_brk_and_rti(void) {
    const C64CpuState before = { PROGRAM, 0, 0, 0, 0xFD, 0x21 };

    harness_start(PLAIN_6502);
    poke(PROGRAM, 0x00);
    poke(0xFFFE, 0x00);
    poke(0xFFFF, 0x04);
    poke(0x0400, 0x40); /* RTI */
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(7, step());
    TEST_ASSERT_EQUAL_HEX16(0x0400, regs().pc);
    TEST_ASSERT_EQUAL_HEX8(0x25, regs().p);
    TEST_ASSERT_EQUAL_HEX8(0x31, peek_ram(0x01FB));
    TEST_ASSERT_EQUAL_UINT(6, step());
    TEST_ASSERT_EQUAL_HEX16(PROGRAM + 2, regs().pc); /* BRK skips a byte */
    TEST_ASSERT_EQUAL_HEX8(0x21, regs().p);
    opcode_covered[0x00] = opcode_covered[0x40] = true;
}

static void test_all_official_opcodes_were_executed(void) {
    unsigned count = 0;

    for (unsigned value = 0; value < 256; value++) {
        char label[16];
        (void)snprintf(label, sizeof label, "$%02X", value);
        TEST_ASSERT_EQUAL_MESSAGE(c64_opcode_is_official((C64Byte)value), opcode_covered[value],
                                  label);
        count += opcode_covered[value];
    }
    TEST_ASSERT_EQUAL_UINT(151, count);
}

void run_cpu_opcode_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_memory_instructions_in_every_addressing_mode);
    RUN_TEST(test_implied_instructions);
    RUN_TEST(test_branches);
    RUN_TEST(test_jumps_and_subroutines);
    RUN_TEST(test_stack_instructions);
    RUN_TEST(test_brk_and_rti);
    RUN_TEST(test_all_official_opcodes_were_executed);
    harness_stop();
}
