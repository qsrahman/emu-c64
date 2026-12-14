/* The modeled undocumented opcodes, so they are checked even without the external vectors. */
#include <stdio.h>

#include "cpu_harness.h"
#include "suites.h"
#include "unity.h"

typedef struct Case {
    const char* name;
    C64Byte opcode, operand;
    C64Byte a, x, sp, m, p;                               /* before */
    C64Byte a_after, x_after, sp_after, m_after, p_after; /* after */
    unsigned cycles;
} Case;

#define ZP_OPERAND 0x10u

static const Case cases[] = {
    /* Read-modify-write combined with an ALU operation, zero page. */
    { "SLO", 0x07, ZP_OPERAND, 0x01, 0, 0xFD, 0x81, 0x20, 0x03, 0, 0xFD, 0x02, 0x21, 5 },
    { "RLA", 0x27, ZP_OPERAND, 0x03, 0, 0xFD, 0x81, 0x21, 0x03, 0, 0xFD, 0x03, 0x21, 5 },
    { "SRE", 0x47, ZP_OPERAND, 0xFF, 0, 0xFD, 0x03, 0x20, 0xFE, 0, 0xFD, 0x01, 0xA1, 5 },
    { "RRA", 0x67, ZP_OPERAND, 0x10, 0, 0xFD, 0x02, 0x20, 0x11, 0, 0xFD, 0x01, 0x20, 5 },
    { "DCP", 0xC7, ZP_OPERAND, 0x40, 0, 0xFD, 0x41, 0x20, 0x40, 0, 0xFD, 0x40, 0x23, 5 },
    { "ISC", 0xE7, ZP_OPERAND, 0x50, 0, 0xFD, 0x0F, 0x21, 0x40, 0, 0xFD, 0x10, 0x21, 5 },
    /* Stores and loads. */
    { "SAX", 0x87, ZP_OPERAND, 0xF0, 0x3C, 0xFD, 0x00, 0x20, 0xF0, 0x3C, 0xFD, 0x30, 0x20, 3 },
    { "LAX", 0xA7, ZP_OPERAND, 0x00, 0x00, 0xFD, 0x80, 0x20, 0x80, 0x80, 0xFD, 0x80, 0xA0, 3 },
    /* Immediate. */
    { "ANC", 0x0B, 0x80, 0xFF, 0, 0xFD, 0, 0x20, 0x80, 0, 0xFD, 0, 0xA1, 2 },
    { "ALR", 0x4B, 0x03, 0xFF, 0, 0xFD, 0, 0x20, 0x01, 0, 0xFD, 0, 0x21, 2 },
    { "ARR", 0x6B, 0xFF, 0xC0, 0, 0xFD, 0, 0x21, 0xE0, 0, 0xFD, 0, 0xA1, 2 },
    { "SBX", 0xCB, 0x01, 0x0F, 0x03, 0xFD, 0, 0x20, 0x0F, 0x02, 0xFD, 0, 0x21, 2 },
    { "SBC $EB", 0xEB, 0x01, 0x05, 0, 0xFD, 0, 0x21, 0x04, 0, 0xFD, 0, 0x21, 2 },
    { "NOP #", 0x80, 0x55, 0x11, 0x22, 0xFD, 0, 0x20, 0x11, 0x22, 0xFD, 0, 0x20, 2 },
    { "NOP zp", 0x04, ZP_OPERAND, 0x11, 0x22, 0xFD, 0x99, 0x20, 0x11, 0x22, 0xFD, 0x99, 0x20, 3 },
};

static void test_modeled_undocumented_opcodes(void) {
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const Case* c = &cases[i];
        const C64CpuState before = { PROGRAM, c->a, c->x, 0, c->sp, c->p };

        harness_start(PLAIN_6502);
        poke(PROGRAM, c->opcode);
        poke(PROGRAM + 1, c->operand);
        poke(ZP_OPERAND, c->m);
        set_regs(&before);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(c->cycles, step(), c->name);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c->a_after, regs().a, c->name);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c->x_after, regs().x, c->name);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c->sp_after, regs().sp, c->name);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c->m_after, peek_ram(ZP_OPERAND), c->name);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c->p_after, regs().p, c->name);
    }
}

/* LAS $0300,Y: A, X and SP all become memory AND SP. */
static void test_las(void) {
    const C64CpuState before = { PROGRAM, 0, 0, 0, 0xF3, 0x20 };

    harness_start(PLAIN_6502);
    poke(PROGRAM, 0xBB);
    poke(PROGRAM + 1, 0x00);
    poke(PROGRAM + 2, 0x03);
    poke(0x0300, 0x9F);
    set_regs(&before);
    TEST_ASSERT_EQUAL_UINT(4, step());
    TEST_ASSERT_EQUAL_HEX8(0x93, regs().a);
    TEST_ASSERT_EQUAL_HEX8(0x93, regs().x);
    TEST_ASSERT_EQUAL_HEX8(0x93, regs().sp);
    TEST_ASSERT_EQUAL_HEX8(0xA0, regs().p);
}

void run_cpu_undocumented_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_modeled_undocumented_opcodes);
    RUN_TEST(test_las);
    harness_stop();
}
