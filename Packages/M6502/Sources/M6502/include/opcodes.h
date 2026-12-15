#ifndef M6502_OPCODES_H
#define M6502_OPCODES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Official mnemonics first, then undocumented ones starting at M6502_OP_SLO. */
typedef enum M6502Mnemonic {
    M6502_OP_ADC,
    M6502_OP_AND,
    M6502_OP_ASL,
    M6502_OP_BCC,
    M6502_OP_BCS,
    M6502_OP_BEQ,
    M6502_OP_BIT,
    M6502_OP_BMI,
    M6502_OP_BNE,
    M6502_OP_BPL,
    M6502_OP_BRK,
    M6502_OP_BVC,
    M6502_OP_BVS,
    M6502_OP_CLC,
    M6502_OP_CLD,
    M6502_OP_CLI,
    M6502_OP_CLV,
    M6502_OP_CMP,
    M6502_OP_CPX,
    M6502_OP_CPY,
    M6502_OP_DEC,
    M6502_OP_DEX,
    M6502_OP_DEY,
    M6502_OP_EOR,
    M6502_OP_INC,
    M6502_OP_INX,
    M6502_OP_INY,
    M6502_OP_JMP,
    M6502_OP_JSR,
    M6502_OP_LDA,
    M6502_OP_LDX,
    M6502_OP_LDY,
    M6502_OP_LSR,
    M6502_OP_NOP,
    M6502_OP_ORA,
    M6502_OP_PHA,
    M6502_OP_PHP,
    M6502_OP_PLA,
    M6502_OP_PLP,
    M6502_OP_ROL,
    M6502_OP_ROR,
    M6502_OP_RTI,
    M6502_OP_RTS,
    M6502_OP_SBC,
    M6502_OP_SEC,
    M6502_OP_SED,
    M6502_OP_SEI,
    M6502_OP_STA,
    M6502_OP_STX,
    M6502_OP_STY,
    M6502_OP_TAX,
    M6502_OP_TAY,
    M6502_OP_TSX,
    M6502_OP_TXA,
    M6502_OP_TXS,
    M6502_OP_TYA,
    M6502_OP_SLO,
    M6502_OP_RLA,
    M6502_OP_SRE,
    M6502_OP_RRA,
    M6502_OP_SAX,
    M6502_OP_LAX,
    M6502_OP_DCP,
    M6502_OP_ISC,
    M6502_OP_ANC,
    M6502_OP_ALR,
    M6502_OP_ARR,
    M6502_OP_SBX,
    M6502_OP_LAS,
    M6502_OP_ANE,
    M6502_OP_LXA,
    M6502_OP_SHA,
    M6502_OP_SHX,
    M6502_OP_SHY,
    M6502_OP_TAS,
    M6502_OP_JAM,
    M6502_OP_COUNT
} M6502Mnemonic;

typedef enum M6502AddressingMode {
    M6502_MODE_IMP, /* implied */
    M6502_MODE_ACC, /* accumulator */
    M6502_MODE_IMM,
    M6502_MODE_ZP,
    M6502_MODE_ZPX,
    M6502_MODE_ZPY,
    M6502_MODE_ABS,
    M6502_MODE_ABX,
    M6502_MODE_ABY,
    M6502_MODE_IND, /* JMP only */
    M6502_MODE_IZX, /* (zp,X) */
    M6502_MODE_IZY, /* (zp),Y */
    M6502_MODE_REL
} M6502AddressingMode;

typedef struct M6502Opcode {
    M6502Mnemonic mnemonic;
    M6502AddressingMode mode;
} M6502Opcode;

M6502Opcode m6502_opcode(uint8_t value);
bool m6502_opcode_is_official(uint8_t value);
/* Undocumented opcodes whose result depends on analog chip behavior: ANE, LXA, SHA, SHX, SHY and
 * TAS. They are modeled as most chips behave, but real chips differ. See README.md. */
bool m6502_opcode_is_unstable(uint8_t value);

/* Instruction length in bytes, 1 to 3. */
unsigned m6502_opcode_length(uint8_t value);

/* Writes e.g. "LDA $1234,X" for the instruction at pc. bytes must hold the opcode and its
 * operands (the caller reads them without side effects). Undocumented mnemonics are prefixed
 * with '*'. The text is truncated to fit size. Returns the instruction length. */
unsigned m6502_disassemble(const uint8_t bytes[3], uint16_t pc, char* out, size_t size);

#endif
