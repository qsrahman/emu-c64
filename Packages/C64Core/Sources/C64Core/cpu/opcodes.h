#ifndef C64_CPU_OPCODES_H
#define C64_CPU_OPCODES_H

#include <stdbool.h>
#include <stddef.h>

#include "c64_types.h"

/* Official mnemonics first, then undocumented ones starting at C64_OP_SLO. */
typedef enum C64Mnemonic {
    C64_OP_ADC,
    C64_OP_AND,
    C64_OP_ASL,
    C64_OP_BCC,
    C64_OP_BCS,
    C64_OP_BEQ,
    C64_OP_BIT,
    C64_OP_BMI,
    C64_OP_BNE,
    C64_OP_BPL,
    C64_OP_BRK,
    C64_OP_BVC,
    C64_OP_BVS,
    C64_OP_CLC,
    C64_OP_CLD,
    C64_OP_CLI,
    C64_OP_CLV,
    C64_OP_CMP,
    C64_OP_CPX,
    C64_OP_CPY,
    C64_OP_DEC,
    C64_OP_DEX,
    C64_OP_DEY,
    C64_OP_EOR,
    C64_OP_INC,
    C64_OP_INX,
    C64_OP_INY,
    C64_OP_JMP,
    C64_OP_JSR,
    C64_OP_LDA,
    C64_OP_LDX,
    C64_OP_LDY,
    C64_OP_LSR,
    C64_OP_NOP,
    C64_OP_ORA,
    C64_OP_PHA,
    C64_OP_PHP,
    C64_OP_PLA,
    C64_OP_PLP,
    C64_OP_ROL,
    C64_OP_ROR,
    C64_OP_RTI,
    C64_OP_RTS,
    C64_OP_SBC,
    C64_OP_SEC,
    C64_OP_SED,
    C64_OP_SEI,
    C64_OP_STA,
    C64_OP_STX,
    C64_OP_STY,
    C64_OP_TAX,
    C64_OP_TAY,
    C64_OP_TSX,
    C64_OP_TXA,
    C64_OP_TXS,
    C64_OP_TYA,
    C64_OP_SLO,
    C64_OP_RLA,
    C64_OP_SRE,
    C64_OP_RRA,
    C64_OP_SAX,
    C64_OP_LAX,
    C64_OP_DCP,
    C64_OP_ISC,
    C64_OP_ANC,
    C64_OP_ALR,
    C64_OP_ARR,
    C64_OP_SBX,
    C64_OP_LAS,
    C64_OP_ANE,
    C64_OP_LXA,
    C64_OP_SHA,
    C64_OP_SHX,
    C64_OP_SHY,
    C64_OP_TAS,
    C64_OP_JAM,
    C64_OP_COUNT
} C64Mnemonic;

typedef enum C64AddressingMode {
    C64_MODE_IMP, /* implied */
    C64_MODE_ACC, /* accumulator */
    C64_MODE_IMM,
    C64_MODE_ZP,
    C64_MODE_ZPX,
    C64_MODE_ZPY,
    C64_MODE_ABS,
    C64_MODE_ABX,
    C64_MODE_ABY,
    C64_MODE_IND, /* JMP only */
    C64_MODE_IZX, /* (zp,X) */
    C64_MODE_IZY, /* (zp),Y */
    C64_MODE_REL
} C64AddressingMode;

typedef struct C64Opcode {
    C64Mnemonic mnemonic;
    C64AddressingMode mode;
} C64Opcode;

C64Opcode c64_opcode(C64Byte value);
bool c64_opcode_is_official(C64Byte value);
/* Undocumented opcodes whose result depends on analog chip behavior: ANE, LXA, SHA, SHX, SHY and
 * TAS. They are modeled as most chips behave, but real chips differ. See docs/cpu-6510.md. */
bool c64_opcode_is_unstable(C64Byte value);

/* Instruction length in bytes, 1 to 3. */
unsigned c64_opcode_length(C64Byte value);

/* Writes e.g. "LDA $1234,X" for the instruction at pc. bytes must hold the opcode and its
 * operands (the caller reads them without side effects). Undocumented mnemonics are prefixed
 * with '*'. The text is truncated to fit size. Returns the instruction length. */
unsigned c64_disassemble(const C64Byte bytes[3], C64Word pc, char* out, size_t size);

#endif
