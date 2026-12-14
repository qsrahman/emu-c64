#include "cpu/cpu6502.h"

#include <stdio.h>
#include <stdlib.h>

#include "core/error.h"
#include "cpu/opcodes.h"

#define STACK_BASE 0x0100u
#define VECTOR_NMI 0xFFFAu
#define VECTOR_RESET 0xFFFCu
#define VECTOR_IRQ 0xFFFEu

/* What the cycles after the first one belong to. */
typedef enum Sequence { SEQ_INSTRUCTION, SEQ_INTERRUPT, SEQ_RESET } Sequence;

/* How an instruction uses its effective address. */
typedef enum Access { ACCESS_READ, ACCESS_WRITE, ACCESS_MODIFY } Access;

struct C64Cpu {
    C64Bus bus;
    C64CpuState r;
    C64Cycle cycles;

    /* Progress through the current sequence. step == 0 means at a boundary. */
    Sequence sequence;
    C64Opcode opcode;
    C64Byte opcode_value;
    unsigned step;
    unsigned access_step; /* cycles spent at the effective address */
    bool accessing;       /* the effective address is resolved */
    C64Word address;      /* effective or intermediate address */
    C64Word base;         /* address before indexing */
    C64Byte pointer;      /* zero page pointer */
    C64Byte data;
    bool jammed;
    bool held; /* RDY stopped the CPU just before the cycle now running */

    /* Interrupts are polled one cycle late, as on the chip: the prev_ copies hold the state at
     * the end of the second to last cycle of an instruction. */
    unsigned irq_sources; /* C64LineSource bits */
    unsigned nmi_sources;
    unsigned rdy_holds;
    bool nmi_line_before;
    bool nmi_pending;
    bool prev_nmi_pending;
    bool irq_ready;
    bool prev_irq_ready;
};

/* ANE and LXA mix A with a value set by the chip's analog behavior. It varies between chips and
 * with temperature; $EE is what most C64s show and what the test suites expect. */
#define ANE_MAGIC 0xEEu

/* ---- memory access ---- */

static C64Byte read_byte(C64Cpu* cpu, unsigned address) {
    return cpu->bus.read(cpu->bus.context, (C64Word)address, C64_BUS_CPU);
}

static void write_byte(C64Cpu* cpu, unsigned address, C64Byte value) {
    cpu->bus.write(cpu->bus.context, (C64Word)address, value, C64_BUS_CPU);
}

static C64Byte fetch(C64Cpu* cpu) {
    const C64Byte value = read_byte(cpu, cpu->r.pc);
    cpu->r.pc++;
    return value;
}

static void push(C64Cpu* cpu, unsigned value) {
    write_byte(cpu, STACK_BASE | cpu->r.sp, (C64Byte)value);
    cpu->r.sp--;
}

static C64Byte pull(C64Cpu* cpu) {
    cpu->r.sp++;
    return read_byte(cpu, STACK_BASE | cpu->r.sp);
}

/* ---- flags and arithmetic ---- */

static void set_flag(C64Cpu* cpu, unsigned flag, bool on) {
    cpu->r.p = (C64Byte)(on ? cpu->r.p | flag : cpu->r.p & ~flag);
}

static bool flag(const C64Cpu* cpu, unsigned mask) {
    return (cpu->r.p & mask) != 0;
}

static C64Byte set_nz(C64Cpu* cpu, unsigned value) {
    const C64Byte byte = (C64Byte)value;
    set_flag(cpu, C64_FLAG_Z, byte == 0);
    set_flag(cpu, C64_FLAG_N, (byte & 0x80u) != 0);
    return byte;
}

static void set_status(C64Cpu* cpu, C64Byte value) {
    cpu->r.p = (C64Byte)((value | C64_FLAG_U) & ~C64_FLAG_B);
}

static void add_with_carry(C64Cpu* cpu, C64Byte value) {
    const unsigned a = cpu->r.a;
    const unsigned carry = flag(cpu, C64_FLAG_C);
    const unsigned binary = a + value + carry;
    unsigned low;
    unsigned sum;

    if (!flag(cpu, C64_FLAG_D)) {
        set_flag(cpu, C64_FLAG_C, binary > 0xFF);
        set_flag(cpu, C64_FLAG_V, (~(a ^ value) & (a ^ binary) & 0x80u) != 0);
        cpu->r.a = set_nz(cpu, binary);
        return;
    }

    /* NMOS decimal mode: Z follows the binary sum, N and V the half-adjusted one. */
    low = (a & 0x0Fu) + (value & 0x0Fu) + carry;
    if (low > 9) {
        low = ((low + 6) & 0x0Fu) + 0x10u;
    }
    sum = (a & 0xF0u) + (value & 0xF0u) + low;
    set_flag(cpu, C64_FLAG_Z, (binary & 0xFFu) == 0);
    set_flag(cpu, C64_FLAG_N, (sum & 0x80u) != 0);
    set_flag(cpu, C64_FLAG_V, (~(a ^ value) & (a ^ sum) & 0x80u) != 0);
    if (sum >= 0xA0) {
        sum += 0x60;
    }
    set_flag(cpu, C64_FLAG_C, sum > 0xFF);
    cpu->r.a = (C64Byte)sum;
}

static void subtract_with_carry(C64Cpu* cpu, C64Byte value) {
    const int a = cpu->r.a;
    const int borrow = !flag(cpu, C64_FLAG_C);
    const bool decimal = flag(cpu, C64_FLAG_D);
    int low;
    int result;

    /* All flags follow the binary subtraction, even in decimal mode. */
    cpu->r.p &= (C64Byte)~C64_FLAG_D;
    add_with_carry(cpu, (C64Byte)~value);
    if (!decimal) {
        return;
    }
    cpu->r.p |= C64_FLAG_D;

    low = (a & 0x0F) - (value & 0x0F) - borrow;
    if (low < 0) {
        low = ((low - 6) & 0x0F) - 0x10;
    }
    result = (a & 0xF0) - (value & 0xF0) + low;
    if (result < 0) {
        result -= 0x60;
    }
    cpu->r.a = (C64Byte)((unsigned)result & 0xFFu);
}

static void compare(C64Cpu* cpu, C64Byte reg, C64Byte value) {
    set_flag(cpu, C64_FLAG_C, reg >= value);
    (void)set_nz(cpu, (unsigned)reg - value);
}

static C64Byte shift_left(C64Cpu* cpu, C64Byte value, unsigned carry_in) {
    set_flag(cpu, C64_FLAG_C, (value & 0x80u) != 0);
    return set_nz(cpu, ((unsigned)value << 1) | carry_in);
}

static C64Byte shift_right(C64Cpu* cpu, C64Byte value, unsigned carry_in) {
    set_flag(cpu, C64_FLAG_C, (value & 0x01u) != 0);
    return set_nz(cpu, ((unsigned)value >> 1) | (carry_in << 7));
}

/* AND then ROR through the adder, with its own flag and decimal rules. */
static void and_rotate_right(C64Cpu* cpu, C64Byte value) {
    const unsigned t = (unsigned)cpu->r.a & value;
    unsigned result = (t >> 1) | ((unsigned)flag(cpu, C64_FLAG_C) << 7);

    (void)set_nz(cpu, result);
    if (!flag(cpu, C64_FLAG_D)) {
        set_flag(cpu, C64_FLAG_C, (result & 0x40u) != 0);
        set_flag(cpu, C64_FLAG_V, (((result >> 6) ^ (result >> 5)) & 1u) != 0);
    } else {
        set_flag(cpu, C64_FLAG_V, ((t ^ result) & 0x40u) != 0);
        if ((t & 0x0Fu) + (t & 0x01u) > 5) {
            result = (result & 0xF0u) | ((result + 6) & 0x0Fu);
        }
        set_flag(cpu, C64_FLAG_C, (t & 0xF0u) + (t & 0x10u) > 0x50);
        if (flag(cpu, C64_FLAG_C)) {
            result += 0x60;
        }
    }
    cpu->r.a = (C64Byte)result;
}

/* ---- operations on the effective address or the registers ---- */

/* Instructions that consume a value read from memory (or an immediate). */
static void execute_read(C64Cpu* cpu, C64Byte value) {
    C64CpuState* r = &cpu->r;

    switch (cpu->opcode.mnemonic) {
        case C64_OP_ADC:
            add_with_carry(cpu, value);
            break;
        case C64_OP_SBC:
            subtract_with_carry(cpu, value);
            break;
        case C64_OP_AND:
            r->a = set_nz(cpu, r->a & value);
            break;
        case C64_OP_ORA:
            r->a = set_nz(cpu, r->a | value);
            break;
        case C64_OP_EOR:
            r->a = set_nz(cpu, r->a ^ value);
            break;
        case C64_OP_BIT:
            set_flag(cpu, C64_FLAG_Z, (r->a & value) == 0);
            set_flag(cpu, C64_FLAG_N, (value & 0x80u) != 0);
            set_flag(cpu, C64_FLAG_V, (value & 0x40u) != 0);
            break;
        case C64_OP_CMP:
            compare(cpu, r->a, value);
            break;
        case C64_OP_CPX:
            compare(cpu, r->x, value);
            break;
        case C64_OP_CPY:
            compare(cpu, r->y, value);
            break;
        case C64_OP_LDA:
            r->a = set_nz(cpu, value);
            break;
        case C64_OP_LDX:
            r->x = set_nz(cpu, value);
            break;
        case C64_OP_LDY:
            r->y = set_nz(cpu, value);
            break;
        case C64_OP_LAX:
            r->a = r->x = set_nz(cpu, value);
            break;
        case C64_OP_LAS:
            r->sp = set_nz(cpu, value & r->sp);
            r->a = r->x = r->sp;
            break;
        case C64_OP_ANC:
            r->a = set_nz(cpu, r->a & value);
            set_flag(cpu, C64_FLAG_C, flag(cpu, C64_FLAG_N));
            break;
        case C64_OP_ALR:
            r->a = shift_right(cpu, (C64Byte)(r->a & value), 0);
            break;
        case C64_OP_ARR:
            and_rotate_right(cpu, value);
            break;
        case C64_OP_SBX: {
            const unsigned both = (unsigned)r->a & r->x;
            set_flag(cpu, C64_FLAG_C, both >= value);
            r->x = set_nz(cpu, both - value);
            break;
        }
        case C64_OP_ANE:
            r->a = set_nz(cpu, (r->a | ANE_MAGIC) & r->x & value);
            break;
        case C64_OP_LXA:
            r->a = r->x = set_nz(cpu, (r->a | ANE_MAGIC) & value);
            break;
        default: /* NOP */
            break;
    }
}

/* The result of a read-modify-write instruction. Undocumented ones also update A. */
static C64Byte execute_modify(C64Cpu* cpu, C64Byte value) {
    const unsigned carry = flag(cpu, C64_FLAG_C);
    C64Byte result = value;

    switch (cpu->opcode.mnemonic) {
        case C64_OP_ASL:
            result = shift_left(cpu, value, 0);
            break;
        case C64_OP_LSR:
            result = shift_right(cpu, value, 0);
            break;
        case C64_OP_ROL:
            result = shift_left(cpu, value, carry);
            break;
        case C64_OP_ROR:
            result = shift_right(cpu, value, carry);
            break;
        case C64_OP_INC:
            result = set_nz(cpu, value + 1u);
            break;
        case C64_OP_DEC:
            result = set_nz(cpu, value - 1u);
            break;
        case C64_OP_SLO:
            result = shift_left(cpu, value, 0);
            cpu->r.a = set_nz(cpu, cpu->r.a | result);
            break;
        case C64_OP_RLA:
            result = shift_left(cpu, value, carry);
            cpu->r.a = set_nz(cpu, cpu->r.a & result);
            break;
        case C64_OP_SRE:
            result = shift_right(cpu, value, 0);
            cpu->r.a = set_nz(cpu, cpu->r.a ^ result);
            break;
        case C64_OP_RRA:
            result = shift_right(cpu, value, carry);
            add_with_carry(cpu, result);
            break;
        case C64_OP_DCP:
            result = (C64Byte)(value - 1u);
            compare(cpu, cpu->r.a, result);
            break;
        case C64_OP_ISC:
            result = (C64Byte)(value + 1u);
            subtract_with_carry(cpu, result);
            break;
        default:
            break;
    }
    return result;
}

/* SHA, SHX, SHY and TAS store a register ANDed with one more than the high byte of the address
 * before indexing, because the chip is still adding to it when it drives the bus. A crossed page
 * takes the result as its high byte too. A DMA just before the write lets the addition settle, and
 * the value goes out whole. */
static C64Byte high_byte_store(C64Cpu* cpu, C64Byte value) {
    const C64Byte masked = (C64Byte)(value & ((cpu->base >> 8) + 1u));
    const bool delayed = cpu->data != 0; /* noted by indexed_cycle */

    if (((cpu->address ^ cpu->base) & 0xFF00u) != 0) {
        cpu->address = (C64Word)((cpu->address & 0x00FFu) | ((unsigned)masked << 8));
    }
    return delayed ? value : masked;
}

static C64Byte store_value(C64Cpu* cpu) {
    switch (cpu->opcode.mnemonic) {
        case C64_OP_STX:
            return cpu->r.x;
        case C64_OP_STY:
            return cpu->r.y;
        case C64_OP_SAX:
            return (C64Byte)(cpu->r.a & cpu->r.x);
        case C64_OP_SHA:
            return high_byte_store(cpu, (C64Byte)(cpu->r.a & cpu->r.x));
        case C64_OP_SHX:
            return high_byte_store(cpu, cpu->r.x);
        case C64_OP_SHY:
            return high_byte_store(cpu, cpu->r.y);
        case C64_OP_TAS:
            cpu->r.sp = (C64Byte)(cpu->r.a & cpu->r.x);
            return high_byte_store(cpu, cpu->r.sp);
        default:
            return cpu->r.a;
    }
}

static void execute_implied(C64Cpu* cpu) {
    C64CpuState* r = &cpu->r;

    switch (cpu->opcode.mnemonic) {
        case C64_OP_CLC:
            set_flag(cpu, C64_FLAG_C, false);
            break;
        case C64_OP_SEC:
            set_flag(cpu, C64_FLAG_C, true);
            break;
        case C64_OP_CLI:
            set_flag(cpu, C64_FLAG_I, false);
            break;
        case C64_OP_SEI:
            set_flag(cpu, C64_FLAG_I, true);
            break;
        case C64_OP_CLD:
            set_flag(cpu, C64_FLAG_D, false);
            break;
        case C64_OP_SED:
            set_flag(cpu, C64_FLAG_D, true);
            break;
        case C64_OP_CLV:
            set_flag(cpu, C64_FLAG_V, false);
            break;
        case C64_OP_TAX:
            r->x = set_nz(cpu, r->a);
            break;
        case C64_OP_TAY:
            r->y = set_nz(cpu, r->a);
            break;
        case C64_OP_TXA:
            r->a = set_nz(cpu, r->x);
            break;
        case C64_OP_TYA:
            r->a = set_nz(cpu, r->y);
            break;
        case C64_OP_TSX:
            r->x = set_nz(cpu, r->sp);
            break;
        case C64_OP_TXS:
            r->sp = r->x;
            break;
        case C64_OP_INX:
            r->x = set_nz(cpu, r->x + 1u);
            break;
        case C64_OP_INY:
            r->y = set_nz(cpu, r->y + 1u);
            break;
        case C64_OP_DEX:
            r->x = set_nz(cpu, r->x - 1u);
            break;
        case C64_OP_DEY:
            r->y = set_nz(cpu, r->y - 1u);
            break;
        default: /* NOP */
            break;
    }
}

static Access access_of(C64Mnemonic mnemonic) {
    switch (mnemonic) {
        case C64_OP_STA:
        case C64_OP_STX:
        case C64_OP_STY:
        case C64_OP_SAX:
        case C64_OP_SHA:
        case C64_OP_SHX:
        case C64_OP_SHY:
        case C64_OP_TAS:
            return ACCESS_WRITE;
        case C64_OP_ASL:
        case C64_OP_LSR:
        case C64_OP_ROL:
        case C64_OP_ROR:
        case C64_OP_INC:
        case C64_OP_DEC:
        case C64_OP_SLO:
        case C64_OP_RLA:
        case C64_OP_SRE:
        case C64_OP_RRA:
        case C64_OP_DCP:
        case C64_OP_ISC:
            return ACCESS_MODIFY;
        default:
            return ACCESS_READ;
    }
}

static bool branch_taken(const C64Cpu* cpu) {
    switch (cpu->opcode.mnemonic) {
        case C64_OP_BPL:
            return !flag(cpu, C64_FLAG_N);
        case C64_OP_BMI:
            return flag(cpu, C64_FLAG_N);
        case C64_OP_BVC:
            return !flag(cpu, C64_FLAG_V);
        case C64_OP_BVS:
            return flag(cpu, C64_FLAG_V);
        case C64_OP_BCC:
            return !flag(cpu, C64_FLAG_C);
        case C64_OP_BCS:
            return flag(cpu, C64_FLAG_C);
        case C64_OP_BNE:
            return !flag(cpu, C64_FLAG_Z);
        default:
            return flag(cpu, C64_FLAG_Z);
    }
}

/* ---- cycle sequences. Each call is one cycle; true ends the sequence. ---- */

static bool access_cycle(C64Cpu* cpu) {
    const unsigned n = cpu->access_step++;

    switch (access_of(cpu->opcode.mnemonic)) {
        case ACCESS_READ:
            execute_read(cpu, read_byte(cpu, cpu->address));
            return true;
        case ACCESS_WRITE: {
            const C64Byte value = store_value(cpu); /* may change the address */
            write_byte(cpu, cpu->address, value);
            return true;
        }
        case ACCESS_MODIFY:
            break;
    }
    if (n == 0) {
        cpu->data = read_byte(cpu, cpu->address);
    } else if (n == 1) {
        write_byte(cpu, cpu->address, cpu->data); /* NMOS writes the old value back first */
        cpu->data = execute_modify(cpu, cpu->data);
    } else {
        write_byte(cpu, cpu->address, cpu->data);
        return true;
    }
    return false;
}

/* The cycle after indexing. The chip first uses the address without the carry into the high
 * byte; reads that did not cross a page can finish right there. */
static bool indexed_cycle(C64Cpu* cpu) {
    const C64Word partial = (C64Word)((cpu->base & 0xFF00u) | (cpu->address & 0x00FFu));

    cpu->accessing = true;
    if (partial == cpu->address && access_of(cpu->opcode.mnemonic) == ACCESS_READ) {
        return access_cycle(cpu);
    }
    cpu->data = cpu->held;
    (void)read_byte(cpu, partial);
    return false;
}

static void index_base(C64Cpu* cpu, C64Byte high, C64Byte index) {
    cpu->base = (C64Word)(cpu->address | ((unsigned)high << 8));
    cpu->address = (C64Word)(cpu->base + index);
}

/* Cycles of instructions that use an effective address. */
static bool addressed_cycle(C64Cpu* cpu) {
    const unsigned step = cpu->step;

    if (cpu->accessing) {
        return access_cycle(cpu);
    }
    switch (cpu->opcode.mode) {
        case C64_MODE_IMM:
            execute_read(cpu, fetch(cpu));
            return true;
        case C64_MODE_ZP:
            cpu->address = fetch(cpu);
            cpu->accessing = true;
            return false;
        case C64_MODE_ZPX:
        case C64_MODE_ZPY:
            if (step == 1) {
                cpu->address = fetch(cpu);
                return false;
            }
            (void)read_byte(cpu, cpu->address);
            cpu->address =
                (C64Byte)(cpu->address + (cpu->opcode.mode == C64_MODE_ZPX ? cpu->r.x : cpu->r.y));
            cpu->accessing = true;
            return false;
        case C64_MODE_ABS:
            if (step == 1) {
                cpu->address = fetch(cpu);
                return false;
            }
            cpu->address = (C64Word)(cpu->address | ((unsigned)fetch(cpu) << 8));
            cpu->accessing = true;
            return false;
        case C64_MODE_ABX:
        case C64_MODE_ABY:
            if (step == 1) {
                cpu->address = fetch(cpu);
                return false;
            }
            if (step == 2) {
                index_base(cpu, fetch(cpu), cpu->opcode.mode == C64_MODE_ABX ? cpu->r.x : cpu->r.y);
                return false;
            }
            return indexed_cycle(cpu);
        case C64_MODE_IZX:
            if (step == 1) {
                cpu->pointer = fetch(cpu);
            } else if (step == 2) {
                (void)read_byte(cpu, cpu->pointer);
                cpu->pointer = (C64Byte)(cpu->pointer + cpu->r.x);
            } else if (step == 3) {
                cpu->address = read_byte(cpu, cpu->pointer);
            } else {
                cpu->address =
                    (C64Word)(cpu->address |
                              ((unsigned)read_byte(cpu, (C64Byte)(cpu->pointer + 1)) << 8));
                cpu->accessing = true;
            }
            return false;
        case C64_MODE_IZY:
            if (step == 1) {
                cpu->pointer = fetch(cpu);
            } else if (step == 2) {
                cpu->address = read_byte(cpu, cpu->pointer);
            } else if (step == 3) {
                index_base(cpu, read_byte(cpu, (C64Byte)(cpu->pointer + 1)), cpu->r.y);
            } else {
                return indexed_cycle(cpu);
            }
            return false;
        default:
            return true;
    }
}

static bool branch_cycle(C64Cpu* cpu) {
    if (cpu->step == 1) {
        cpu->data = fetch(cpu);
        return !branch_taken(cpu);
    }
    if (cpu->step == 2) {
        /* A taken branch does not see an IRQ that arrived during its operand fetch. */
        if (cpu->irq_ready && !cpu->prev_irq_ready) {
            cpu->irq_ready = false;
        }
        (void)read_byte(cpu, cpu->r.pc);
        cpu->address = (C64Word)(cpu->r.pc + cpu->data - (cpu->data >= 0x80 ? 0x100 : 0));
        if ((cpu->address & 0xFF00u) == (cpu->r.pc & 0xFF00u)) {
            cpu->r.pc = cpu->address;
            return true;
        }
        cpu->r.pc = (C64Word)((cpu->r.pc & 0xFF00u) | (cpu->address & 0x00FFu));
        return false;
    }
    (void)read_byte(cpu, cpu->r.pc);
    cpu->r.pc = cpu->address;
    return true;
}

/* Pushes P and chooses the vector. A pending NMI hijacks BRK and IRQ here. */
static void push_status(C64Cpu* cpu, bool from_brk) {
    push(cpu, cpu->r.p | (from_brk ? C64_FLAG_B : 0u));
    if (cpu->nmi_pending) {
        cpu->nmi_pending = false;
        cpu->address = VECTOR_NMI;
    } else {
        cpu->address = VECTOR_IRQ;
    }
}

/* Cycles 2 to 7 of BRK, IRQ and NMI. */
static bool interrupt_cycle(C64Cpu* cpu, bool from_brk) {
    switch (cpu->step) {
        case 1:
            if (from_brk) {
                (void)fetch(cpu); /* BRK skips a padding byte */
            } else {
                (void)read_byte(cpu, cpu->r.pc);
            }
            return false;
        case 2:
            push(cpu, cpu->r.pc >> 8);
            return false;
        case 3:
            push(cpu, cpu->r.pc & 0xFFu);
            return false;
        case 4:
            push_status(cpu, from_brk);
            return false;
        case 5:
            cpu->data = read_byte(cpu, cpu->address);
            set_flag(cpu, C64_FLAG_I, true);
            return false;
        default:
            cpu->r.pc = (C64Word)(cpu->data | ((unsigned)read_byte(cpu, cpu->address + 1u) << 8));
            return true;
    }
}

/* Cycles 2 to 7 of reset: an interrupt sequence with the stack writes turned into reads. */
static bool reset_cycle(C64Cpu* cpu) {
    switch (cpu->step) {
        case 1:
            (void)read_byte(cpu, cpu->r.pc);
            return false;
        case 2:
        case 3:
        case 4:
            (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            cpu->r.sp--;
            return false;
        case 5:
            cpu->data = read_byte(cpu, VECTOR_RESET);
            set_flag(cpu, C64_FLAG_I, true);
            return false;
        default:
            cpu->r.pc = (C64Word)(cpu->data | ((unsigned)read_byte(cpu, VECTOR_RESET + 1u) << 8));
            return true;
    }
}

static bool jump_cycle(C64Cpu* cpu) {
    if (cpu->step == 1) {
        cpu->address = fetch(cpu);
        return false;
    }
    if (cpu->step == 2) {
        cpu->address = (C64Word)(cpu->address | ((unsigned)fetch(cpu) << 8));
        if (cpu->opcode.mode == C64_MODE_ABS) {
            cpu->r.pc = cpu->address;
            return true;
        }
        return false;
    }
    if (cpu->step == 3) {
        cpu->data = read_byte(cpu, cpu->address);
        return false;
    }
    /* The pointer's high byte does not carry: JMP ($xxFF) wraps within the page. */
    cpu->r.pc = (C64Word)(cpu->data | ((unsigned)read_byte(cpu, (cpu->address & 0xFF00u) |
                                                                    ((cpu->address + 1u) & 0x00FFu))
                                       << 8));
    return true;
}

static bool instruction_cycle(C64Cpu* cpu) {
    const unsigned step = cpu->step;

    switch (cpu->opcode.mnemonic) {
        case C64_OP_BRK:
            return interrupt_cycle(cpu, true);
        case C64_OP_JMP:
            return jump_cycle(cpu);
        case C64_OP_JSR:
            if (step == 1) {
                cpu->address = fetch(cpu);
            } else if (step == 2) {
                (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            } else if (step == 3) {
                push(cpu, cpu->r.pc >> 8);
            } else if (step == 4) {
                push(cpu, cpu->r.pc & 0xFFu);
            } else {
                cpu->r.pc = (C64Word)(cpu->address | ((unsigned)read_byte(cpu, cpu->r.pc) << 8));
                return true;
            }
            return false;
        case C64_OP_RTS:
        case C64_OP_RTI:
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
            } else if (step == 2) {
                (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            } else if (cpu->opcode.mnemonic == C64_OP_RTI) {
                if (step == 3) {
                    set_status(cpu, pull(cpu));
                } else if (step == 4) {
                    cpu->address = pull(cpu);
                } else {
                    cpu->r.pc = (C64Word)(cpu->address | ((unsigned)pull(cpu) << 8));
                    return true;
                }
            } else if (step == 3) {
                cpu->address = pull(cpu);
            } else if (step == 4) {
                cpu->address = (C64Word)(cpu->address | ((unsigned)pull(cpu) << 8));
            } else {
                (void)read_byte(cpu, cpu->address);
                cpu->r.pc = (C64Word)(cpu->address + 1u);
                return true;
            }
            return false;
        case C64_OP_PHA:
        case C64_OP_PHP:
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
                return false;
            }
            push(cpu, cpu->opcode.mnemonic == C64_OP_PHA ? cpu->r.a : cpu->r.p | C64_FLAG_B);
            return true;
        case C64_OP_PLA:
        case C64_OP_PLP:
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
            } else if (step == 2) {
                (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            } else {
                if (cpu->opcode.mnemonic == C64_OP_PLA) {
                    cpu->r.a = set_nz(cpu, pull(cpu));
                } else {
                    set_status(cpu, pull(cpu));
                }
                return true;
            }
            return false;
        case C64_OP_JAM:
            /* The chip stops sequencing and keeps reading $FFFF. */
            (void)read_byte(cpu, step == 1 ? cpu->r.pc : 0xFFFFu);
            cpu->jammed = true;
            return false;
        default:
            break;
    }

    switch (cpu->opcode.mode) {
        case C64_MODE_IMP:
            (void)read_byte(cpu, cpu->r.pc);
            execute_implied(cpu);
            return true;
        case C64_MODE_ACC:
            (void)read_byte(cpu, cpu->r.pc);
            cpu->r.a = execute_modify(cpu, cpu->r.a);
            return true;
        case C64_MODE_REL:
            return branch_cycle(cpu);
        default:
            return addressed_cycle(cpu);
    }
}

/* The first cycle: fetch an opcode, or discard it and enter an interrupt sequence. */
static void first_cycle(C64Cpu* cpu) {
    cpu->accessing = false;
    cpu->access_step = 0;

    if (cpu->sequence == SEQ_RESET) {
        (void)read_byte(cpu, cpu->r.pc);
    } else if (cpu->prev_irq_ready || cpu->prev_nmi_pending) {
        cpu->sequence = SEQ_INTERRUPT;
        (void)read_byte(cpu, cpu->r.pc);
    } else {
        cpu->sequence = SEQ_INSTRUCTION;
        cpu->opcode_value = fetch(cpu);
        cpu->opcode = c64_opcode(cpu->opcode_value);
    }
    cpu->step = 1;
}

static void detect_nmi_edge(C64Cpu* cpu) {
    const bool line = cpu->nmi_sources != 0;
    if (line && !cpu->nmi_line_before) {
        cpu->nmi_pending = true;
    }
    cpu->nmi_line_before = line;
}

static void sample_interrupts(C64Cpu* cpu) {
    cpu->prev_nmi_pending = cpu->nmi_pending;
    detect_nmi_edge(cpu);
    cpu->prev_irq_ready = cpu->irq_ready;
    cpu->irq_ready = cpu->irq_sources != 0 && !flag(cpu, C64_FLAG_I);
}

/* Whether the coming cycle drives the bus: the only kind RDY cannot stop. */
static bool next_cycle_writes(const C64Cpu* cpu) {
    const unsigned step = cpu->step;

    if (step == 0 || cpu->sequence == SEQ_RESET) {
        return false;
    }
    if (cpu->sequence == SEQ_INTERRUPT || cpu->opcode.mnemonic == C64_OP_BRK) {
        return step >= 2 && step <= 4; /* PC and P are pushed */
    }
    switch (cpu->opcode.mnemonic) {
        case C64_OP_JSR:
            return step == 3 || step == 4;
        case C64_OP_PHA:
        case C64_OP_PHP:
            return step == 2;
        default:
            break;
    }
    if (!cpu->accessing) {
        return false;
    }
    switch (access_of(cpu->opcode.mnemonic)) {
        case ACCESS_WRITE:
            return true;
        case ACCESS_MODIFY:
            return cpu->access_step >= 1;
        case ACCESS_READ:
            break;
    }
    return false;
}

/* ---- public interface ---- */

static void restart_sequencer(C64Cpu* cpu, Sequence sequence) {
    cpu->sequence = sequence;
    cpu->step = 0;
    cpu->jammed = false;
    cpu->held = false;
    cpu->nmi_pending = false;
    cpu->prev_nmi_pending = false;
    cpu->irq_ready = false;
    cpu->prev_irq_ready = false;
}

C64Cpu* c64_cpu_create(const C64Bus* bus, C64Error* error) {
    C64Cpu* cpu;

    if (bus == NULL || bus->read == NULL || bus->write == NULL) {
        (void)c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "invalid CPU bus");
        return NULL;
    }
    cpu = calloc(1, sizeof *cpu);
    if (cpu == NULL) {
        (void)c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate CPU");
        return NULL;
    }
    cpu->bus = *bus;
    cpu->r.p = C64_FLAG_U | C64_FLAG_I;
    c64_cpu_reset(cpu);
    return cpu;
}

void c64_cpu_destroy(C64Cpu* cpu) {
    free(cpu);
}

void c64_cpu_reset(C64Cpu* cpu) {
    restart_sequencer(cpu, SEQ_RESET);
}

void c64_cpu_tick(C64Cpu* cpu) {
    bool entered_handler = false;

    if (cpu->rdy_holds != 0 && !next_cycle_writes(cpu)) {
        detect_nmi_edge(cpu); /* the edge detector keeps running while the CPU waits */
        cpu->held = true;
        cpu->cycles++;
        return;
    }
    if (cpu->step == 0) {
        first_cycle(cpu);
    } else {
        bool done = false;

        switch (cpu->sequence) {
            case SEQ_INSTRUCTION:
                done = instruction_cycle(cpu);
                break;
            case SEQ_INTERRUPT:
                done = interrupt_cycle(cpu, false);
                break;
            case SEQ_RESET:
                done = reset_cycle(cpu);
                break;
        }
        /* Held at 2 while jammed so the counter cannot wrap back to a boundary. */
        cpu->step = done ? 0 : (cpu->jammed ? 2 : cpu->step + 1);
        if (done) {
            entered_handler =
                cpu->sequence != SEQ_INSTRUCTION || cpu->opcode.mnemonic == C64_OP_BRK;
            cpu->sequence = SEQ_INSTRUCTION;
        }
    }
    cpu->held = false;
    sample_interrupts(cpu);
    /* Reset, BRK, IRQ and NMI do not poll: the handler's first instruction always runs. A
     * latched NMI stays pending until that instruction polls it. */
    if (entered_handler) {
        cpu->prev_nmi_pending = false;
    }
    cpu->cycles++;
}

unsigned c64_cpu_step(C64Cpu* cpu) {
    unsigned cycles = 0;

    do {
        c64_cpu_tick(cpu);
        cycles++;
    } while (cpu->step != 0 && !cpu->jammed);
    return cycles;
}

bool c64_cpu_at_boundary(const C64Cpu* cpu) {
    return cpu->step == 0;
}

bool c64_cpu_is_jammed(const C64Cpu* cpu) {
    return cpu->jammed;
}

C64Cycle c64_cpu_cycles(const C64Cpu* cpu) {
    return cpu->cycles;
}

static void set_line(unsigned* sources, C64LineSource source, bool asserted) {
    *sources = asserted ? *sources | (unsigned)source : *sources & ~(unsigned)source;
}

void c64_cpu_set_irq(C64Cpu* cpu, C64LineSource source, bool asserted) {
    set_line(&cpu->irq_sources, source, asserted);
}

void c64_cpu_set_nmi(C64Cpu* cpu, C64LineSource source, bool asserted) {
    set_line(&cpu->nmi_sources, source, asserted);
}

void c64_cpu_set_rdy_hold(C64Cpu* cpu, C64LineSource source, bool held) {
    set_line(&cpu->rdy_holds, source, held);
}

void c64_cpu_get_state(const C64Cpu* cpu, C64CpuState* state) {
    *state = cpu->r;
}

unsigned c64_cpu_instruction_cycle(const C64Cpu* cpu) {
    return cpu->step;
}

void c64_cpu_set_state(C64Cpu* cpu, const C64CpuState* state) {
    restart_sequencer(cpu, SEQ_INSTRUCTION);
    cpu->r = *state;
    set_status(cpu, state->p);
}

static C64Byte peek(const C64Cpu* cpu, C64Word address) {
    return cpu->bus.read(cpu->bus.context, address, C64_BUS_DEBUG);
}

void c64_cpu_trace(const C64Cpu* cpu, char* out, size_t size) {
    C64Byte bytes[3] = { peek(cpu, cpu->r.pc), 0, 0 };
    const unsigned length = c64_opcode_length(bytes[0]);
    char hex[9] = "";
    char text[20];

    for (unsigned i = 1; i < length; i++) {
        bytes[i] = peek(cpu, (C64Word)(cpu->r.pc + i));
    }
    for (unsigned i = 0; i < length; i++) {
        (void)snprintf(hex + 3 * i, sizeof hex - 3 * i, "%02X%s", (unsigned)bytes[i],
                       i + 1 < length ? " " : "");
    }
    (void)c64_disassemble(bytes, cpu->r.pc, text, sizeof text);
    (void)snprintf(out, size, "%04X  %-8s  %-12s A:%02X X:%02X Y:%02X SP:%02X P:%02X CYC:%llu",
                   (unsigned)cpu->r.pc, hex, text, (unsigned)cpu->r.a, (unsigned)cpu->r.x,
                   (unsigned)cpu->r.y, (unsigned)cpu->r.sp, (unsigned)cpu->r.p,
                   (unsigned long long)cpu->cycles);
}
