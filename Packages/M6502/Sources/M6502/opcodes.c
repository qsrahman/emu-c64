#include "opcodes.h"

#include <stdio.h>

#define O(mnemonic, mode) { M6502_OP_##mnemonic, M6502_MODE_##mode }

/* clang-format off */
static const M6502Opcode table[256] = {
    /* 00 */ O(BRK,IMP), O(ORA,IZX), O(JAM,IMP), O(SLO,IZX), O(NOP,ZP),  O(ORA,ZP),  O(ASL,ZP),  O(SLO,ZP),
    /* 08 */ O(PHP,IMP), O(ORA,IMM), O(ASL,ACC), O(ANC,IMM), O(NOP,ABS), O(ORA,ABS), O(ASL,ABS), O(SLO,ABS),
    /* 10 */ O(BPL,REL), O(ORA,IZY), O(JAM,IMP), O(SLO,IZY), O(NOP,ZPX), O(ORA,ZPX), O(ASL,ZPX), O(SLO,ZPX),
    /* 18 */ O(CLC,IMP), O(ORA,ABY), O(NOP,IMP), O(SLO,ABY), O(NOP,ABX), O(ORA,ABX), O(ASL,ABX), O(SLO,ABX),
    /* 20 */ O(JSR,ABS), O(AND,IZX), O(JAM,IMP), O(RLA,IZX), O(BIT,ZP),  O(AND,ZP),  O(ROL,ZP),  O(RLA,ZP),
    /* 28 */ O(PLP,IMP), O(AND,IMM), O(ROL,ACC), O(ANC,IMM), O(BIT,ABS), O(AND,ABS), O(ROL,ABS), O(RLA,ABS),
    /* 30 */ O(BMI,REL), O(AND,IZY), O(JAM,IMP), O(RLA,IZY), O(NOP,ZPX), O(AND,ZPX), O(ROL,ZPX), O(RLA,ZPX),
    /* 38 */ O(SEC,IMP), O(AND,ABY), O(NOP,IMP), O(RLA,ABY), O(NOP,ABX), O(AND,ABX), O(ROL,ABX), O(RLA,ABX),
    /* 40 */ O(RTI,IMP), O(EOR,IZX), O(JAM,IMP), O(SRE,IZX), O(NOP,ZP),  O(EOR,ZP),  O(LSR,ZP),  O(SRE,ZP),
    /* 48 */ O(PHA,IMP), O(EOR,IMM), O(LSR,ACC), O(ALR,IMM), O(JMP,ABS), O(EOR,ABS), O(LSR,ABS), O(SRE,ABS),
    /* 50 */ O(BVC,REL), O(EOR,IZY), O(JAM,IMP), O(SRE,IZY), O(NOP,ZPX), O(EOR,ZPX), O(LSR,ZPX), O(SRE,ZPX),
    /* 58 */ O(CLI,IMP), O(EOR,ABY), O(NOP,IMP), O(SRE,ABY), O(NOP,ABX), O(EOR,ABX), O(LSR,ABX), O(SRE,ABX),
    /* 60 */ O(RTS,IMP), O(ADC,IZX), O(JAM,IMP), O(RRA,IZX), O(NOP,ZP),  O(ADC,ZP),  O(ROR,ZP),  O(RRA,ZP),
    /* 68 */ O(PLA,IMP), O(ADC,IMM), O(ROR,ACC), O(ARR,IMM), O(JMP,IND), O(ADC,ABS), O(ROR,ABS), O(RRA,ABS),
    /* 70 */ O(BVS,REL), O(ADC,IZY), O(JAM,IMP), O(RRA,IZY), O(NOP,ZPX), O(ADC,ZPX), O(ROR,ZPX), O(RRA,ZPX),
    /* 78 */ O(SEI,IMP), O(ADC,ABY), O(NOP,IMP), O(RRA,ABY), O(NOP,ABX), O(ADC,ABX), O(ROR,ABX), O(RRA,ABX),
    /* 80 */ O(NOP,IMM), O(STA,IZX), O(NOP,IMM), O(SAX,IZX), O(STY,ZP),  O(STA,ZP),  O(STX,ZP),  O(SAX,ZP),
    /* 88 */ O(DEY,IMP), O(NOP,IMM), O(TXA,IMP), O(ANE,IMM), O(STY,ABS), O(STA,ABS), O(STX,ABS), O(SAX,ABS),
    /* 90 */ O(BCC,REL), O(STA,IZY), O(JAM,IMP), O(SHA,IZY), O(STY,ZPX), O(STA,ZPX), O(STX,ZPY), O(SAX,ZPY),
    /* 98 */ O(TYA,IMP), O(STA,ABY), O(TXS,IMP), O(TAS,ABY), O(SHY,ABX), O(STA,ABX), O(SHX,ABY), O(SHA,ABY),
    /* A0 */ O(LDY,IMM), O(LDA,IZX), O(LDX,IMM), O(LAX,IZX), O(LDY,ZP),  O(LDA,ZP),  O(LDX,ZP),  O(LAX,ZP),
    /* A8 */ O(TAY,IMP), O(LDA,IMM), O(TAX,IMP), O(LXA,IMM), O(LDY,ABS), O(LDA,ABS), O(LDX,ABS), O(LAX,ABS),
    /* B0 */ O(BCS,REL), O(LDA,IZY), O(JAM,IMP), O(LAX,IZY), O(LDY,ZPX), O(LDA,ZPX), O(LDX,ZPY), O(LAX,ZPY),
    /* B8 */ O(CLV,IMP), O(LDA,ABY), O(TSX,IMP), O(LAS,ABY), O(LDY,ABX), O(LDA,ABX), O(LDX,ABY), O(LAX,ABY),
    /* C0 */ O(CPY,IMM), O(CMP,IZX), O(NOP,IMM), O(DCP,IZX), O(CPY,ZP),  O(CMP,ZP),  O(DEC,ZP),  O(DCP,ZP),
    /* C8 */ O(INY,IMP), O(CMP,IMM), O(DEX,IMP), O(SBX,IMM), O(CPY,ABS), O(CMP,ABS), O(DEC,ABS), O(DCP,ABS),
    /* D0 */ O(BNE,REL), O(CMP,IZY), O(JAM,IMP), O(DCP,IZY), O(NOP,ZPX), O(CMP,ZPX), O(DEC,ZPX), O(DCP,ZPX),
    /* D8 */ O(CLD,IMP), O(CMP,ABY), O(NOP,IMP), O(DCP,ABY), O(NOP,ABX), O(CMP,ABX), O(DEC,ABX), O(DCP,ABX),
    /* E0 */ O(CPX,IMM), O(SBC,IZX), O(NOP,IMM), O(ISC,IZX), O(CPX,ZP),  O(SBC,ZP),  O(INC,ZP),  O(ISC,ZP),
    /* E8 */ O(INX,IMP), O(SBC,IMM), O(NOP,IMP), O(SBC,IMM), O(CPX,ABS), O(SBC,ABS), O(INC,ABS), O(ISC,ABS),
    /* F0 */ O(BEQ,REL), O(SBC,IZY), O(JAM,IMP), O(ISC,IZY), O(NOP,ZPX), O(SBC,ZPX), O(INC,ZPX), O(ISC,ZPX),
    /* F8 */ O(SED,IMP), O(SBC,ABY), O(NOP,IMP), O(ISC,ABY), O(NOP,ABX), O(SBC,ABX), O(INC,ABX), O(ISC,ABX),
};

static const char names[M6502_OP_COUNT][4] = {
    "ADC", "AND", "ASL", "BCC", "BCS", "BEQ", "BIT", "BMI", "BNE", "BPL", "BRK", "BVC", "BVS",
    "CLC", "CLD", "CLI", "CLV", "CMP", "CPX", "CPY", "DEC", "DEX", "DEY", "EOR", "INC", "INX",
    "INY", "JMP", "JSR", "LDA", "LDX", "LDY", "LSR", "NOP", "ORA", "PHA", "PHP", "PLA", "PLP",
    "ROL", "ROR", "RTI", "RTS", "SBC", "SEC", "SED", "SEI", "STA", "STX", "STY", "TAX", "TAY",
    "TSX", "TXA", "TXS", "TYA",
    "SLO", "RLA", "SRE", "RRA", "SAX", "LAX", "DCP", "ISC", "ANC", "ALR", "ARR", "SBX", "LAS",
    "ANE", "LXA", "SHA", "SHX", "SHY", "TAS", "JAM",
};
/* clang-format on */

M6502Opcode m6502_opcode(uint8_t value) {
    return table[value];
}

bool m6502_opcode_is_official(uint8_t value) {
    const M6502Mnemonic mnemonic = table[value].mnemonic;

    if (mnemonic == M6502_OP_NOP) {
        return value == 0xEA;
    }
    return mnemonic < M6502_OP_SLO && value != 0xEB; /* $EB duplicates SBC #imm */
}

bool m6502_opcode_is_unstable(uint8_t value) {
    const M6502Mnemonic mnemonic = table[value].mnemonic;

    return mnemonic >= M6502_OP_ANE && mnemonic <= M6502_OP_TAS;
}

unsigned m6502_opcode_length(uint8_t value) {
    switch (table[value].mode) {
        case M6502_MODE_IMP:
        case M6502_MODE_ACC:
            return 1;
        case M6502_MODE_ABS:
        case M6502_MODE_ABX:
        case M6502_MODE_ABY:
        case M6502_MODE_IND:
            return 3;
        default:
            return 2;
    }
}

unsigned m6502_disassemble(const uint8_t bytes[3], uint16_t pc, char* out, size_t size) {
    const M6502Opcode opcode = table[bytes[0]];
    const char* prefix = m6502_opcode_is_official(bytes[0]) ? "" : "*";
    const char* name = names[opcode.mnemonic];
    const unsigned zp = bytes[1];
    const unsigned word = (unsigned)bytes[1] | ((unsigned)bytes[2] << 8);
    char operand[16] = "";

    switch (opcode.mode) {
        case M6502_MODE_IMP:
            break;
        case M6502_MODE_ACC:
            (void)snprintf(operand, sizeof operand, " A");
            break;
        case M6502_MODE_IMM:
            (void)snprintf(operand, sizeof operand, " #$%02X", zp);
            break;
        case M6502_MODE_ZP:
            (void)snprintf(operand, sizeof operand, " $%02X", zp);
            break;
        case M6502_MODE_ZPX:
            (void)snprintf(operand, sizeof operand, " $%02X,X", zp);
            break;
        case M6502_MODE_ZPY:
            (void)snprintf(operand, sizeof operand, " $%02X,Y", zp);
            break;
        case M6502_MODE_ABS:
            (void)snprintf(operand, sizeof operand, " $%04X", word);
            break;
        case M6502_MODE_ABX:
            (void)snprintf(operand, sizeof operand, " $%04X,X", word);
            break;
        case M6502_MODE_ABY:
            (void)snprintf(operand, sizeof operand, " $%04X,Y", word);
            break;
        case M6502_MODE_IND:
            (void)snprintf(operand, sizeof operand, " ($%04X)", word);
            break;
        case M6502_MODE_IZX:
            (void)snprintf(operand, sizeof operand, " ($%02X,X)", zp);
            break;
        case M6502_MODE_IZY:
            (void)snprintf(operand, sizeof operand, " ($%02X),Y", zp);
            break;
        case M6502_MODE_REL: {
            /* The offset is signed and relative to the following instruction. */
            const unsigned target = (unsigned)pc + 2u + zp - (zp >= 0x80 ? 0x100u : 0u);
            (void)snprintf(operand, sizeof operand, " $%04X", target & 0xFFFFu);
            break;
        }
    }
    (void)snprintf(out, size, "%s%s%s", prefix, name, operand);
    return m6502_opcode_length(bytes[0]);
}
