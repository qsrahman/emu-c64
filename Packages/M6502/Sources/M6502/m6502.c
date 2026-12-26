#include "m6502.h"

#include <stdio.h>
#include <stdlib.h>

#include "opcodes.h"

#define STACK_BASE 0x0100u
#define VECTOR_NMI 0xFFFAu
#define VECTOR_RESET 0xFFFCu
#define VECTOR_IRQ 0xFFFEu

/* What the cycles after the first one belong to. */
typedef enum Sequence { SEQ_INSTRUCTION, SEQ_INTERRUPT, SEQ_RESET } Sequence;

/* How an instruction uses its effective address. */
typedef enum Access { ACCESS_READ, ACCESS_WRITE, ACCESS_MODIFY } Access;

struct M6502 {
    M6502Bus bus;
    M6502State r;
    uint64_t cycles;

    /* Progress through the current sequence. step == 0 means at a boundary. */
    Sequence sequence;
    M6502Opcode opcode;
    uint8_t opcode_value;
    unsigned step;
    unsigned access_step; /* cycles spent at the effective address */
    bool accessing;       /* the effective address is resolved */
    uint16_t address;     /* effective or intermediate address */
    uint16_t base;        /* address before indexing */
    uint8_t pointer;      /* zero page pointer */
    uint8_t data;
    bool jammed;
    bool held;    /* RDY stopped the CPU just before the cycle now running */
    bool so_lost; /* an SO edge in the cycle just run does not set V */
    uint8_t ane_magic;
    uint8_t ane_held_magic; /* used when held is set */

    /* Interrupts are polled one cycle late, as on the chip: the prev_ copies hold the state at
     * the end of the second to last cycle of an instruction. */
    bool irq_line;
    bool nmi_line;
    bool rdy_held;
    bool nmi_line_before;
    bool nmi_pending;
    bool nmi_ready;
    bool prev_nmi_pending;
    bool irq_ready;
    bool prev_irq_ready;
};

/* ANE and LXA mix A with a value set by the chip's analog behavior. It varies between chips and
 * with temperature; $EE is what the single-step test suites expect, and ANE's can be changed with
 * m6502_set_ane_magic. */
#define ANE_MAGIC 0xEEu
#define LXA_MAGIC 0xEEu

/* ---- memory access ---- */

static uint8_t read_byte(M6502* cpu, unsigned address) {
    return cpu->bus.read(cpu->bus.context, (uint16_t)address);
}

static void write_byte(M6502* cpu, unsigned address, uint8_t value) {
    cpu->bus.write(cpu->bus.context, (uint16_t)address, value);
}

static uint8_t fetch(M6502* cpu) {
    const uint8_t value = read_byte(cpu, cpu->r.pc);
    cpu->r.pc++;
    return value;
}

static void push(M6502* cpu, unsigned value) {
    write_byte(cpu, STACK_BASE | cpu->r.sp, (uint8_t)value);
    cpu->r.sp--;
}

static uint8_t pull(M6502* cpu) {
    cpu->r.sp++;
    return read_byte(cpu, STACK_BASE | cpu->r.sp);
}

/* ---- flags and arithmetic ---- */

static void set_flag(M6502* cpu, unsigned flag, bool on) {
    cpu->r.p = (uint8_t)(on ? cpu->r.p | flag : cpu->r.p & ~flag);
}

static bool flag(const M6502* cpu, unsigned mask) {
    return (cpu->r.p & mask) != 0;
}

static uint8_t set_nz(M6502* cpu, unsigned value) {
    const uint8_t byte = (uint8_t)value;
    set_flag(cpu, M6502_FLAG_Z, byte == 0);
    set_flag(cpu, M6502_FLAG_N, (byte & 0x80u) != 0);
    return byte;
}

static void set_status(M6502* cpu, uint8_t value) {
    cpu->r.p = (uint8_t)((value | M6502_FLAG_U) & ~M6502_FLAG_B);
}

static void add_with_carry(M6502* cpu, uint8_t value) {
    const unsigned a = cpu->r.a;
    const unsigned carry = flag(cpu, M6502_FLAG_C);
    const unsigned binary = a + value + carry;
    unsigned low;
    unsigned sum;

    if (!flag(cpu, M6502_FLAG_D)) {
        set_flag(cpu, M6502_FLAG_C, binary > 0xFF);
        set_flag(cpu, M6502_FLAG_V, (~(a ^ value) & (a ^ binary) & 0x80u) != 0);
        cpu->r.a = set_nz(cpu, binary);
        return;
    }

    /* NMOS decimal mode: Z follows the binary sum, N and V the half-adjusted one. */
    low = (a & 0x0Fu) + (value & 0x0Fu) + carry;
    if (low > 9) {
        low = ((low + 6) & 0x0Fu) + 0x10u;
    }
    sum = (a & 0xF0u) + (value & 0xF0u) + low;
    set_flag(cpu, M6502_FLAG_Z, (binary & 0xFFu) == 0);
    set_flag(cpu, M6502_FLAG_N, (sum & 0x80u) != 0);
    set_flag(cpu, M6502_FLAG_V, (~(a ^ value) & (a ^ sum) & 0x80u) != 0);
    if (sum >= 0xA0) {
        sum += 0x60;
    }
    set_flag(cpu, M6502_FLAG_C, sum > 0xFF);
    cpu->r.a = (uint8_t)sum;
}

static void subtract_with_carry(M6502* cpu, uint8_t value) {
    const int a = cpu->r.a;
    const int borrow = !flag(cpu, M6502_FLAG_C);
    const bool decimal = flag(cpu, M6502_FLAG_D);
    int low;
    int result;

    /* All flags follow the binary subtraction, even in decimal mode. */
    cpu->r.p &= (uint8_t)~M6502_FLAG_D;
    add_with_carry(cpu, (uint8_t)~value);
    if (!decimal) {
        return;
    }
    cpu->r.p |= M6502_FLAG_D;

    low = (a & 0x0F) - (value & 0x0F) - borrow;
    if (low < 0) {
        low = ((low - 6) & 0x0F) - 0x10;
    }
    result = (a & 0xF0) - (value & 0xF0) + low;
    if (result < 0) {
        result -= 0x60;
    }
    cpu->r.a = (uint8_t)((unsigned)result & 0xFFu);
}

static void compare(M6502* cpu, uint8_t reg, uint8_t value) {
    set_flag(cpu, M6502_FLAG_C, reg >= value);
    (void)set_nz(cpu, (unsigned)reg - value);
}

static uint8_t shift_left(M6502* cpu, uint8_t value, unsigned carry_in) {
    set_flag(cpu, M6502_FLAG_C, (value & 0x80u) != 0);
    return set_nz(cpu, ((unsigned)value << 1) | carry_in);
}

static uint8_t shift_right(M6502* cpu, uint8_t value, unsigned carry_in) {
    set_flag(cpu, M6502_FLAG_C, (value & 0x01u) != 0);
    return set_nz(cpu, ((unsigned)value >> 1) | (carry_in << 7));
}

/* AND then ROR through the adder, with its own flag and decimal rules. */
static void and_rotate_right(M6502* cpu, uint8_t value) {
    const unsigned t = (unsigned)cpu->r.a & value;
    unsigned result = (t >> 1) | ((unsigned)flag(cpu, M6502_FLAG_C) << 7);

    (void)set_nz(cpu, result);
    if (!flag(cpu, M6502_FLAG_D)) {
        set_flag(cpu, M6502_FLAG_C, (result & 0x40u) != 0);
        set_flag(cpu, M6502_FLAG_V, (((result >> 6) ^ (result >> 5)) & 1u) != 0);
    } else {
        set_flag(cpu, M6502_FLAG_V, ((t ^ result) & 0x40u) != 0);
        if ((t & 0x0Fu) + (t & 0x01u) > 5) {
            result = (result & 0xF0u) | ((result + 6) & 0x0Fu);
        }
        set_flag(cpu, M6502_FLAG_C, (t & 0xF0u) + (t & 0x10u) > 0x50);
        if (flag(cpu, M6502_FLAG_C)) {
            result += 0x60;
        }
    }
    cpu->r.a = (uint8_t)result;
}

/* ---- operations on the effective address or the registers ---- */

/* Instructions that consume a value read from memory (or an immediate). */
static void execute_read(M6502* cpu, uint8_t value) {
    M6502State* r = &cpu->r;

    switch (cpu->opcode.mnemonic) {
        case M6502_OP_ADC:
            add_with_carry(cpu, value);
            break;
        case M6502_OP_SBC:
            subtract_with_carry(cpu, value);
            break;
        case M6502_OP_AND:
            r->a = set_nz(cpu, r->a & value);
            break;
        case M6502_OP_ORA:
            r->a = set_nz(cpu, r->a | value);
            break;
        case M6502_OP_EOR:
            r->a = set_nz(cpu, r->a ^ value);
            break;
        case M6502_OP_BIT:
            set_flag(cpu, M6502_FLAG_Z, (r->a & value) == 0);
            set_flag(cpu, M6502_FLAG_N, (value & 0x80u) != 0);
            set_flag(cpu, M6502_FLAG_V, (value & 0x40u) != 0);
            break;
        case M6502_OP_CMP:
            compare(cpu, r->a, value);
            break;
        case M6502_OP_CPX:
            compare(cpu, r->x, value);
            break;
        case M6502_OP_CPY:
            compare(cpu, r->y, value);
            break;
        case M6502_OP_LDA:
            r->a = set_nz(cpu, value);
            break;
        case M6502_OP_LDX:
            r->x = set_nz(cpu, value);
            break;
        case M6502_OP_LDY:
            r->y = set_nz(cpu, value);
            break;
        case M6502_OP_LAX:
            r->a = r->x = set_nz(cpu, value);
            break;
        case M6502_OP_LAS:
            r->sp = set_nz(cpu, value & r->sp);
            r->a = r->x = r->sp;
            break;
        case M6502_OP_ANC:
            r->a = set_nz(cpu, r->a & value);
            set_flag(cpu, M6502_FLAG_C, flag(cpu, M6502_FLAG_N));
            break;
        case M6502_OP_ALR:
            r->a = shift_right(cpu, (uint8_t)(r->a & value), 0);
            break;
        case M6502_OP_ARR:
            and_rotate_right(cpu, value);
            break;
        case M6502_OP_SBX: {
            const unsigned both = (unsigned)r->a & r->x;
            set_flag(cpu, M6502_FLAG_C, both >= value);
            r->x = set_nz(cpu, both - value);
            break;
        }
        case M6502_OP_ANE:
            r->a = set_nz(
                cpu, (r->a | (cpu->held ? cpu->ane_held_magic : cpu->ane_magic)) & r->x & value);
            break;
        case M6502_OP_LXA:
            r->a = r->x = set_nz(cpu, (r->a | LXA_MAGIC) & value);
            break;
        default: /* NOP */
            break;
    }
}

/* The result of a read-modify-write instruction. Undocumented ones also update A. */
static uint8_t execute_modify(M6502* cpu, uint8_t value) {
    const unsigned carry = flag(cpu, M6502_FLAG_C);
    uint8_t result = value;

    switch (cpu->opcode.mnemonic) {
        case M6502_OP_ASL:
            result = shift_left(cpu, value, 0);
            break;
        case M6502_OP_LSR:
            result = shift_right(cpu, value, 0);
            break;
        case M6502_OP_ROL:
            result = shift_left(cpu, value, carry);
            break;
        case M6502_OP_ROR:
            result = shift_right(cpu, value, carry);
            break;
        case M6502_OP_INC:
            result = set_nz(cpu, value + 1u);
            break;
        case M6502_OP_DEC:
            result = set_nz(cpu, value - 1u);
            break;
        case M6502_OP_SLO:
            result = shift_left(cpu, value, 0);
            cpu->r.a = set_nz(cpu, cpu->r.a | result);
            break;
        case M6502_OP_RLA:
            result = shift_left(cpu, value, carry);
            cpu->r.a = set_nz(cpu, cpu->r.a & result);
            break;
        case M6502_OP_SRE:
            result = shift_right(cpu, value, 0);
            cpu->r.a = set_nz(cpu, cpu->r.a ^ result);
            break;
        case M6502_OP_RRA:
            result = shift_right(cpu, value, carry);
            add_with_carry(cpu, result);
            break;
        case M6502_OP_DCP:
            result = (uint8_t)(value - 1u);
            compare(cpu, cpu->r.a, result);
            break;
        case M6502_OP_ISC:
            result = (uint8_t)(value + 1u);
            subtract_with_carry(cpu, result);
            break;
        default:
            break;
    }
    return result;
}

/* SHA, SHX, SHY and TAS: the register value they store, before the AND with the high byte. */
static uint8_t high_byte_operand(const M6502* cpu) {
    switch (cpu->opcode.mnemonic) {
        case M6502_OP_SHX:
            return cpu->r.x;
        case M6502_OP_SHY:
            return cpu->r.y;
        default:
            return (uint8_t)(cpu->r.a & cpu->r.x); /* SHA and TAS */
    }
}

static uint8_t high_byte_mask(const M6502* cpu) {
    return (uint8_t)(high_byte_operand(cpu) & ((cpu->base >> 8) + 1u));
}

/* Where they write: after a page crossing the masked value replaces the high byte. */
static uint16_t high_byte_address(const M6502* cpu) {
    if (((cpu->address ^ cpu->base) & 0xFF00u) == 0) {
        return cpu->address;
    }
    return (uint16_t)((cpu->address & 0x00FFu) | ((unsigned)high_byte_mask(cpu) << 8));
}

/* SHA, SHX, SHY and TAS store a register ANDed with one more than the high byte of the address
 * before indexing, because the chip is still adding to it when it drives the bus. A crossed page
 * takes the result as its high byte too. A DMA just before the write lets the addition settle, and
 * the value goes out whole. */
static uint8_t high_byte_store(M6502* cpu) {
    const uint8_t value = high_byte_operand(cpu);
    const uint8_t masked = high_byte_mask(cpu);
    const bool delayed = cpu->data != 0; /* noted by indexed_cycle */

    cpu->address = high_byte_address(cpu);
    return delayed ? value : masked;
}

static uint8_t store_value(M6502* cpu) {
    switch (cpu->opcode.mnemonic) {
        case M6502_OP_STX:
            return cpu->r.x;
        case M6502_OP_STY:
            return cpu->r.y;
        case M6502_OP_SAX:
            return (uint8_t)(cpu->r.a & cpu->r.x);
        case M6502_OP_SHA:
        case M6502_OP_SHX:
        case M6502_OP_SHY:
            return high_byte_store(cpu);
        case M6502_OP_TAS:
            cpu->r.sp = (uint8_t)(cpu->r.a & cpu->r.x);
            return high_byte_store(cpu);
        default:
            return cpu->r.a;
    }
}

static void execute_implied(M6502* cpu) {
    M6502State* r = &cpu->r;

    switch (cpu->opcode.mnemonic) {
        case M6502_OP_CLC:
            set_flag(cpu, M6502_FLAG_C, false);
            break;
        case M6502_OP_SEC:
            set_flag(cpu, M6502_FLAG_C, true);
            break;
        case M6502_OP_CLI:
            set_flag(cpu, M6502_FLAG_I, false);
            break;
        case M6502_OP_SEI:
            set_flag(cpu, M6502_FLAG_I, true);
            break;
        case M6502_OP_CLD:
            set_flag(cpu, M6502_FLAG_D, false);
            break;
        case M6502_OP_SED:
            set_flag(cpu, M6502_FLAG_D, true);
            break;
        case M6502_OP_CLV:
            set_flag(cpu, M6502_FLAG_V, false);
            break;
        case M6502_OP_TAX:
            r->x = set_nz(cpu, r->a);
            break;
        case M6502_OP_TAY:
            r->y = set_nz(cpu, r->a);
            break;
        case M6502_OP_TXA:
            r->a = set_nz(cpu, r->x);
            break;
        case M6502_OP_TYA:
            r->a = set_nz(cpu, r->y);
            break;
        case M6502_OP_TSX:
            r->x = set_nz(cpu, r->sp);
            break;
        case M6502_OP_TXS:
            r->sp = r->x;
            break;
        case M6502_OP_INX:
            r->x = set_nz(cpu, r->x + 1u);
            break;
        case M6502_OP_INY:
            r->y = set_nz(cpu, r->y + 1u);
            break;
        case M6502_OP_DEX:
            r->x = set_nz(cpu, r->x - 1u);
            break;
        case M6502_OP_DEY:
            r->y = set_nz(cpu, r->y - 1u);
            break;
        default: /* NOP */
            break;
    }
}

static Access access_of(M6502Mnemonic mnemonic) {
    switch (mnemonic) {
        case M6502_OP_STA:
        case M6502_OP_STX:
        case M6502_OP_STY:
        case M6502_OP_SAX:
        case M6502_OP_SHA:
        case M6502_OP_SHX:
        case M6502_OP_SHY:
        case M6502_OP_TAS:
            return ACCESS_WRITE;
        case M6502_OP_ASL:
        case M6502_OP_LSR:
        case M6502_OP_ROL:
        case M6502_OP_ROR:
        case M6502_OP_INC:
        case M6502_OP_DEC:
        case M6502_OP_SLO:
        case M6502_OP_RLA:
        case M6502_OP_SRE:
        case M6502_OP_RRA:
        case M6502_OP_DCP:
        case M6502_OP_ISC:
            return ACCESS_MODIFY;
        default:
            return ACCESS_READ;
    }
}

static bool branch_taken(const M6502* cpu) {
    switch (cpu->opcode.mnemonic) {
        case M6502_OP_BPL:
            return !flag(cpu, M6502_FLAG_N);
        case M6502_OP_BMI:
            return flag(cpu, M6502_FLAG_N);
        case M6502_OP_BVC:
            return !flag(cpu, M6502_FLAG_V);
        case M6502_OP_BVS:
            return flag(cpu, M6502_FLAG_V);
        case M6502_OP_BCC:
            return !flag(cpu, M6502_FLAG_C);
        case M6502_OP_BCS:
            return flag(cpu, M6502_FLAG_C);
        case M6502_OP_BNE:
            return !flag(cpu, M6502_FLAG_Z);
        default:
            return flag(cpu, M6502_FLAG_Z);
    }
}

/* ---- cycle sequences. Each call is one cycle; true ends the sequence. ---- */

static bool access_cycle(M6502* cpu) {
    const unsigned n = cpu->access_step++;

    switch (access_of(cpu->opcode.mnemonic)) {
        case ACCESS_READ:
            execute_read(cpu, read_byte(cpu, cpu->address));
            return true;
        case ACCESS_WRITE: {
            const uint8_t value = store_value(cpu); /* may change the address */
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
static bool indexed_cycle(M6502* cpu) {
    const uint16_t partial = (uint16_t)((cpu->base & 0xFF00u) | (cpu->address & 0x00FFu));

    cpu->accessing = true;
    if (partial == cpu->address && access_of(cpu->opcode.mnemonic) == ACCESS_READ) {
        return access_cycle(cpu);
    }
    cpu->data = cpu->held;
    uint16_t address = partial;
    if (cpu->held) {
        /* The high byte is fixed even while RDY holds this read, so the read that gets through has
         * it: for SHA, SHX, SHY and TAS already the replaced one. */
        const bool high_byte_write = access_of(cpu->opcode.mnemonic) == ACCESS_WRITE &&
                                     m6502_opcode_is_unstable(cpu->opcode_value);
        address = high_byte_write ? high_byte_address(cpu) : cpu->address;
    }
    (void)read_byte(cpu, address);
    return false;
}

static void index_base(M6502* cpu, uint8_t high, uint8_t index) {
    cpu->base = (uint16_t)(cpu->address | ((unsigned)high << 8));
    cpu->address = (uint16_t)(cpu->base + index);
}

/* Cycles of instructions that use an effective address. */
static bool addressed_cycle(M6502* cpu) {
    const unsigned step = cpu->step;

    if (cpu->accessing) {
        return access_cycle(cpu);
    }
    switch (cpu->opcode.mode) {
        case M6502_MODE_IMM:
            execute_read(cpu, fetch(cpu));
            return true;
        case M6502_MODE_ZP:
            cpu->address = fetch(cpu);
            cpu->accessing = true;
            return false;
        case M6502_MODE_ZPX:
        case M6502_MODE_ZPY:
            if (step == 1) {
                cpu->address = fetch(cpu);
                return false;
            }
            (void)read_byte(cpu, cpu->address);
            cpu->address = (uint8_t)(cpu->address +
                                     (cpu->opcode.mode == M6502_MODE_ZPX ? cpu->r.x : cpu->r.y));
            cpu->accessing = true;
            return false;
        case M6502_MODE_ABS:
            if (step == 1) {
                cpu->address = fetch(cpu);
                return false;
            }
            cpu->address = (uint16_t)(cpu->address | ((unsigned)fetch(cpu) << 8));
            cpu->accessing = true;
            return false;
        case M6502_MODE_ABX:
        case M6502_MODE_ABY:
            if (step == 1) {
                cpu->address = fetch(cpu);
                return false;
            }
            if (step == 2) {
                index_base(cpu, fetch(cpu),
                           cpu->opcode.mode == M6502_MODE_ABX ? cpu->r.x : cpu->r.y);
                return false;
            }
            return indexed_cycle(cpu);
        case M6502_MODE_IZX:
            if (step == 1) {
                cpu->pointer = fetch(cpu);
            } else if (step == 2) {
                (void)read_byte(cpu, cpu->pointer);
                cpu->pointer = (uint8_t)(cpu->pointer + cpu->r.x);
            } else if (step == 3) {
                cpu->address = read_byte(cpu, cpu->pointer);
            } else {
                cpu->address =
                    (uint16_t)(cpu->address |
                               ((unsigned)read_byte(cpu, (uint8_t)(cpu->pointer + 1)) << 8));
                cpu->accessing = true;
            }
            return false;
        case M6502_MODE_IZY:
            if (step == 1) {
                cpu->pointer = fetch(cpu);
            } else if (step == 2) {
                cpu->address = read_byte(cpu, cpu->pointer);
            } else if (step == 3) {
                index_base(cpu, read_byte(cpu, (uint8_t)(cpu->pointer + 1)), cpu->r.y);
            } else {
                return indexed_cycle(cpu);
            }
            return false;
        default:
            return true;
    }
}

static bool branch_cycle(M6502* cpu) {
    if (cpu->step == 1) {
        cpu->data = fetch(cpu);
        return !branch_taken(cpu);
    }
    if (cpu->step == 2) {
        /* A taken branch acts on its first poll, not on what arrived during the operand fetch. */
        cpu->irq_ready = cpu->prev_irq_ready;
        cpu->nmi_ready = cpu->prev_nmi_pending;
        (void)read_byte(cpu, cpu->r.pc);
        cpu->address = (uint16_t)(cpu->r.pc + cpu->data - (cpu->data >= 0x80 ? 0x100 : 0));
        if ((cpu->address & 0xFF00u) == (cpu->r.pc & 0xFF00u)) {
            cpu->r.pc = cpu->address;
            return true;
        }
        cpu->r.pc = (uint16_t)((cpu->r.pc & 0xFF00u) | (cpu->address & 0x00FFu));
        return false;
    }
    /* As in indexed_cycle: RDY lets a forward branch's page fix happen early. */
    (void)read_byte(cpu, cpu->held && cpu->data < 0x80 ? cpu->address : cpu->r.pc);
    /* Crossing a page polls again, and either poll is enough. */
    cpu->irq_ready = cpu->irq_ready || cpu->prev_irq_ready;
    cpu->nmi_ready = cpu->nmi_ready || cpu->prev_nmi_pending;
    cpu->r.pc = cpu->address;
    return true;
}

static void drop_nmi(M6502* cpu) {
    cpu->nmi_pending = false;
    cpu->nmi_ready = false;
}

/* Pushes P and chooses the vector. An NMI seen by the previous cycle hijacks BRK and IRQ here. */
static void push_status(M6502* cpu, bool from_brk) {
    push(cpu, cpu->r.p | (from_brk ? M6502_FLAG_B : 0u));
    if (cpu->nmi_ready) {
        drop_nmi(cpu);
        cpu->address = VECTOR_NMI;
    } else {
        cpu->address = VECTOR_IRQ;
    }
}

/* Cycles 2 to 7 of BRK, IRQ and NMI. */
static bool interrupt_cycle(M6502* cpu, bool from_brk) {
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
            set_flag(cpu, M6502_FLAG_I, true);
            if (cpu->address == VECTOR_NMI) {
                drop_nmi(cpu); /* an edge this late in an NMI sequence is lost */
            }
            return false;
        default:
            cpu->r.pc = (uint16_t)(cpu->data | ((unsigned)read_byte(cpu, cpu->address + 1u) << 8));
            return true;
    }
}

/* Cycles 2 to 7 of reset: an interrupt sequence with the stack writes turned into reads. */
static bool reset_cycle(M6502* cpu) {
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
            set_flag(cpu, M6502_FLAG_I, true);
            return false;
        default:
            cpu->r.pc = (uint16_t)(cpu->data | ((unsigned)read_byte(cpu, VECTOR_RESET + 1u) << 8));
            return true;
    }
}

static bool jump_cycle(M6502* cpu) {
    if (cpu->step == 1) {
        cpu->address = fetch(cpu);
        return false;
    }
    if (cpu->step == 2) {
        cpu->address = (uint16_t)(cpu->address | ((unsigned)fetch(cpu) << 8));
        if (cpu->opcode.mode == M6502_MODE_ABS) {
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
    cpu->r.pc =
        (uint16_t)(cpu->data | ((unsigned)read_byte(
                                    cpu, (cpu->address & 0xFF00u) | ((cpu->address + 1u) & 0x00FFu))
                                << 8));
    return true;
}

static bool instruction_cycle(M6502* cpu) {
    const unsigned step = cpu->step;

    switch (cpu->opcode.mnemonic) {
        case M6502_OP_BRK:
            return interrupt_cycle(cpu, true);
        case M6502_OP_JMP:
            return jump_cycle(cpu);
        case M6502_OP_JSR:
            if (step == 1) {
                cpu->address = fetch(cpu);
            } else if (step == 2) {
                (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            } else if (step == 3) {
                push(cpu, cpu->r.pc >> 8);
            } else if (step == 4) {
                push(cpu, cpu->r.pc & 0xFFu);
            } else {
                cpu->r.pc = (uint16_t)(cpu->address | ((unsigned)read_byte(cpu, cpu->r.pc) << 8));
                return true;
            }
            return false;
        case M6502_OP_RTS:
        case M6502_OP_RTI:
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
            } else if (step == 2) {
                (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            } else if (cpu->opcode.mnemonic == M6502_OP_RTI) {
                if (step == 3) {
                    set_status(cpu, pull(cpu));
                } else if (step == 4) {
                    cpu->address = pull(cpu);
                } else {
                    cpu->r.pc = (uint16_t)(cpu->address | ((unsigned)pull(cpu) << 8));
                    return true;
                }
            } else if (step == 3) {
                cpu->address = pull(cpu);
            } else if (step == 4) {
                cpu->address = (uint16_t)(cpu->address | ((unsigned)pull(cpu) << 8));
            } else {
                (void)read_byte(cpu, cpu->address);
                cpu->r.pc = (uint16_t)(cpu->address + 1u);
                return true;
            }
            return false;
        case M6502_OP_PHA:
        case M6502_OP_PHP:
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
                return false;
            }
            push(cpu, cpu->opcode.mnemonic == M6502_OP_PHA ? cpu->r.a : cpu->r.p | M6502_FLAG_B);
            return true;
        case M6502_OP_PLA:
        case M6502_OP_PLP:
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
            } else if (step == 2) {
                (void)read_byte(cpu, STACK_BASE | cpu->r.sp);
            } else {
                if (cpu->opcode.mnemonic == M6502_OP_PLA) {
                    cpu->r.a = set_nz(cpu, pull(cpu));
                } else {
                    set_status(cpu, pull(cpu));
                }
                return true;
            }
            return false;
        case M6502_OP_JAM:
            /* The chip stops sequencing: after the byte at PC it reads $FFFF, twice $FFFE and then
             * $FFFF for good. data counts those reads up to 3. */
            if (step == 1) {
                (void)read_byte(cpu, cpu->r.pc);
                cpu->data = 0;
            } else {
                (void)read_byte(cpu, cpu->data == 1 || cpu->data == 2 ? 0xFFFEu : 0xFFFFu);
                if (cpu->data < 3) {
                    cpu->data++;
                }
            }
            cpu->jammed = true;
            return false;
        default:
            break;
    }

    switch (cpu->opcode.mode) {
        case M6502_MODE_IMP:
            (void)read_byte(cpu, cpu->r.pc);
            execute_implied(cpu);
            return true;
        case M6502_MODE_ACC:
            (void)read_byte(cpu, cpu->r.pc);
            cpu->r.a = execute_modify(cpu, cpu->r.a);
            return true;
        case M6502_MODE_REL:
            return branch_cycle(cpu);
        default:
            return addressed_cycle(cpu);
    }
}

/* Interrupts and reset run BRK's sequence on the chip, and no earlier opcode's rules apply to them. */
static void clear_opcode(M6502* cpu) {
    cpu->opcode_value = 0;
    cpu->opcode = m6502_opcode(0);
}

/* The first cycle: fetch an opcode, or discard it and enter an interrupt sequence. */
static void first_cycle(M6502* cpu) {
    cpu->accessing = false;
    cpu->access_step = 0;

    if (cpu->sequence == SEQ_RESET) {
        (void)read_byte(cpu, cpu->r.pc);
    } else if (cpu->prev_irq_ready || cpu->prev_nmi_pending) {
        cpu->sequence = SEQ_INTERRUPT;
        clear_opcode(cpu);
        (void)read_byte(cpu, cpu->r.pc);
    } else {
        cpu->sequence = SEQ_INSTRUCTION;
        cpu->opcode_value = fetch(cpu);
        cpu->opcode = m6502_opcode(cpu->opcode_value);
    }
    cpu->step = 1;
}

/* An edge in the first six cycles of reset is never taken, as on the netlist; one in the seventh
 * or later is, after the first instruction. A cycle RDY holds keeps the step it holds. */
static void detect_nmi_edge(M6502* cpu) {
    const bool line = cpu->nmi_line;
    const bool in_early_reset = cpu->sequence == SEQ_RESET && cpu->step < 6;
    if (line && !cpu->nmi_line_before && !in_early_reset) {
        cpu->nmi_pending = true;
    }
    cpu->nmi_line_before = line;
}

/* BRK, IRQ and NMI share one sequence. */
static bool in_interrupt_sequence(const M6502* cpu) {
    return cpu->sequence == SEQ_INTERRUPT ||
           (cpu->sequence == SEQ_INSTRUCTION && cpu->opcode.mnemonic == M6502_OP_BRK);
}

/* NMI is not polled in cycles 5 and 6 of an interrupt sequence, so the handler's first instruction
 * runs. A cycle 7 held by RDY is polled again. */
static void blind_nmi_poll(M6502* cpu) {
    if (in_interrupt_sequence(cpu) && (cpu->step == 5 || (cpu->step == 6 && !cpu->held))) {
        cpu->nmi_ready = false;
    }
}

static void sample_interrupts(M6502* cpu) {
    cpu->prev_nmi_pending = cpu->nmi_ready;
    cpu->nmi_ready = cpu->nmi_pending;
    cpu->prev_irq_ready = cpu->irq_ready;
    cpu->irq_ready = cpu->irq_line && !flag(cpu, M6502_FLAG_I);
    blind_nmi_poll(cpu);
}

/* The inputs are watched while RDY holds the CPU, so an interrupt that arrives then is polled as
 * soon as the CPU goes on; one already seen stays seen. CLI and SEI have nothing to read in their
 * second cycle and change I while held there, so the new value already decides. */
static void sample_interrupts_while_held(M6502* cpu) {
    bool masked = flag(cpu, M6502_FLAG_I);

    cpu->nmi_ready = cpu->nmi_ready || cpu->nmi_pending;
    blind_nmi_poll(cpu);
    if (cpu->step == 1 && cpu->sequence == SEQ_INSTRUCTION) {
        if (cpu->opcode.mnemonic == M6502_OP_CLI) {
            masked = false;
        } else if (cpu->opcode.mnemonic == M6502_OP_SEI) {
            return; /* what was seen with I clear stays seen; nothing new is */
        }
    }
    cpu->irq_ready = cpu->irq_ready || (cpu->irq_line && !masked);
}

/* Whether the coming cycle drives the bus: the only kind RDY cannot stop. */
static bool next_cycle_writes(const M6502* cpu) {
    const unsigned step = cpu->step;

    if (step == 0 || cpu->sequence == SEQ_RESET) {
        return false;
    }
    if (in_interrupt_sequence(cpu)) {
        return step >= 2 && step <= 4; /* PC and P are pushed */
    }
    switch (cpu->opcode.mnemonic) {
        case M6502_OP_JSR:
            return step == 3 || step == 4;
        case M6502_OP_PHA:
        case M6502_OP_PHP:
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

/* ---- the SO pin ---- */

/* The instructions whose own V wins over an SO edge in their last cycle and in the fetch after. */
static bool is_arithmetic(M6502Mnemonic mnemonic) {
    switch (mnemonic) {
        case M6502_OP_ADC:
        case M6502_OP_SBC:
        case M6502_OP_CLV:
        case M6502_OP_RRA:
        case M6502_OP_ISC:
        case M6502_OP_ARR:
            return true;
        default:
            return false;
    }
}

/* Whether an SO edge in the coming cycle is lost to the instruction just finished. After CLV that
 * lasts while RDY holds the next fetch; after the others it covers its first cycle only. */
static bool fetch_loses_so(const M6502* cpu) {
    return cpu->step == 0 && cpu->sequence == SEQ_INSTRUCTION &&
           is_arithmetic(cpu->opcode.mnemonic) &&
           (!cpu->held || cpu->opcode.mnemonic == M6502_OP_CLV);
}

/* Whether the instruction cycle just run writes V itself, or is one in which RRA or ISC drop an
 * edge. writing says whether it was a write. */
static bool cycle_loses_so(const M6502* cpu, bool writing) {
    const M6502Mnemonic mnemonic = cpu->opcode.mnemonic;

    if (cpu->step == 0) {
        return is_arithmetic(mnemonic) || mnemonic == M6502_OP_BIT || mnemonic == M6502_OP_PLP;
    }
    if (mnemonic == M6502_OP_RTI) {
        return cpu->step == 4; /* P is pulled */
    }
    return writing && next_cycle_writes(cpu) &&
           (mnemonic == M6502_OP_RRA || mnemonic == M6502_OP_ISC);
}

/* ---- public interface ---- */

static void restart_sequencer(M6502* cpu, Sequence sequence) {
    cpu->sequence = sequence;
    cpu->step = 0;
    cpu->jammed = false;
    cpu->held = false;
    cpu->so_lost = false;
    clear_opcode(cpu);
    drop_nmi(cpu);
    cpu->prev_nmi_pending = false;
    cpu->irq_ready = false;
    cpu->prev_irq_ready = false;
}

void m6502_set_ane_magic(M6502* cpu, uint8_t magic, uint8_t held_magic) {
    cpu->ane_magic = magic;
    cpu->ane_held_magic = held_magic;
}

M6502* m6502_create(const M6502Bus* bus) {
    M6502* cpu;

    if (bus == NULL || bus->read == NULL || bus->write == NULL) {
        return NULL;
    }
    cpu = calloc(1, sizeof *cpu);
    if (cpu == NULL) {
        return NULL;
    }
    cpu->bus = *bus;
    m6502_set_ane_magic(cpu, ANE_MAGIC, ANE_MAGIC);
    cpu->r.p = M6502_FLAG_U | M6502_FLAG_I;
    m6502_reset(cpu);
    return cpu;
}

void m6502_destroy(M6502* cpu) {
    free(cpu);
}

void m6502_reset(M6502* cpu) {
    restart_sequencer(cpu, SEQ_RESET);
}

void m6502_tick(M6502* cpu) {
    bool finished_reset = false;
    bool so_lost = fetch_loses_so(cpu);

    /* Before the cycle, so that dropping a late NMI covers an edge in this very cycle. */
    detect_nmi_edge(cpu);
    /* An edge too late for the IRQ vector counts only if the line is still asserted in cycle 7. */
    if (in_interrupt_sequence(cpu) && cpu->step == 6 && !cpu->held && cpu->address == VECTOR_IRQ &&
        !cpu->nmi_line) {
        drop_nmi(cpu);
    }
    if (cpu->rdy_held && !next_cycle_writes(cpu)) {
        cpu->held = true;
        cpu->so_lost = so_lost;
        sample_interrupts_while_held(cpu);
        cpu->cycles++;
        return;
    }
    if (cpu->step == 0) {
        first_cycle(cpu);
    } else {
        const bool instruction = cpu->sequence == SEQ_INSTRUCTION;
        const bool writing = next_cycle_writes(cpu);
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
        so_lost = so_lost || (instruction && cycle_loses_so(cpu, writing));
        if (done) {
            finished_reset = cpu->sequence == SEQ_RESET;
            cpu->sequence = SEQ_INSTRUCTION;
        }
    }
    cpu->held = false;
    cpu->so_lost = so_lost;
    sample_interrupts(cpu);
    /* Reset does not poll: the first instruction runs before an NMI latched during it. */
    if (finished_reset) {
        cpu->prev_nmi_pending = false;
    }
    cpu->cycles++;
}

unsigned m6502_step(M6502* cpu) {
    unsigned cycles = 0;

    do {
        m6502_tick(cpu);
        cycles++;
    } while (cpu->step != 0 && !cpu->jammed);
    return cycles;
}

bool m6502_at_boundary(const M6502* cpu) {
    return cpu->step == 0;
}

bool m6502_is_jammed(const M6502* cpu) {
    return cpu->jammed;
}

uint64_t m6502_cycles(const M6502* cpu) {
    return cpu->cycles;
}

void m6502_set_irq(M6502* cpu, bool asserted) {
    cpu->irq_line = asserted;
}

void m6502_set_nmi(M6502* cpu, bool asserted) {
    cpu->nmi_line = asserted;
}

void m6502_set_rdy_hold(M6502* cpu, bool held) {
    cpu->rdy_held = held;
}

void m6502_set_overflow(M6502* cpu) {
    if (!cpu->so_lost) {
        cpu->r.p |= M6502_FLAG_V;
    }
}

void m6502_get_state(const M6502* cpu, M6502State* state) {
    *state = cpu->r;
}

unsigned m6502_instruction_cycle(const M6502* cpu) {
    return cpu->step;
}

void m6502_set_state(M6502* cpu, const M6502State* state) {
    restart_sequencer(cpu, SEQ_INSTRUCTION);
    cpu->r = *state;
    set_status(cpu, state->p);
}

/* The longest sequence is 8 cycles; anything above this cannot be a CPU in a real state. */
#define MAX_STEP 8u

void m6502_get_snapshot(const M6502* cpu, M6502Snapshot* snapshot) {
    *snapshot = (M6502Snapshot){
        .registers = cpu->r,
        .cycles = cpu->cycles,
        .sequence = (uint8_t)cpu->sequence,
        .opcode = cpu->opcode_value,
        .step = (uint8_t)cpu->step,
        .access_step = (uint8_t)cpu->access_step,
        .accessing = cpu->accessing,
        .address = cpu->address,
        .base = cpu->base,
        .pointer = cpu->pointer,
        .data = cpu->data,
        .jammed = cpu->jammed,
        .held = cpu->held,
        .irq_line = cpu->irq_line,
        .nmi_line = cpu->nmi_line,
        .rdy_held = cpu->rdy_held,
        .nmi_line_before = cpu->nmi_line_before,
        .nmi_pending = cpu->nmi_pending,
        .nmi_ready = cpu->nmi_ready,
        .prev_nmi_pending = cpu->prev_nmi_pending,
        .irq_ready = cpu->irq_ready,
        .prev_irq_ready = cpu->prev_irq_ready,
    };
}

bool m6502_snapshot_is_valid(const M6502Snapshot* snapshot) {
    const uint8_t p = snapshot->registers.p;

    return snapshot->sequence <= SEQ_RESET && snapshot->step <= MAX_STEP &&
           snapshot->access_step <= MAX_STEP && (p & M6502_FLAG_U) != 0 && (p & M6502_FLAG_B) == 0;
}

bool m6502_set_snapshot(M6502* cpu, const M6502Snapshot* snapshot) {
    const M6502State* r = &snapshot->registers;

    if (!m6502_snapshot_is_valid(snapshot)) {
        return false;
    }
    cpu->r = *r;
    cpu->cycles = snapshot->cycles;
    cpu->sequence = (Sequence)snapshot->sequence;
    cpu->opcode_value = snapshot->opcode;
    cpu->opcode = m6502_opcode(snapshot->opcode);
    cpu->step = snapshot->step;
    cpu->access_step = snapshot->access_step;
    cpu->accessing = snapshot->accessing;
    cpu->address = snapshot->address;
    cpu->base = snapshot->base;
    cpu->pointer = snapshot->pointer;
    cpu->data = snapshot->data;
    cpu->jammed = snapshot->jammed;
    cpu->held = snapshot->held;
    cpu->irq_line = snapshot->irq_line;
    cpu->nmi_line = snapshot->nmi_line;
    cpu->rdy_held = snapshot->rdy_held;
    cpu->nmi_line_before = snapshot->nmi_line_before;
    cpu->nmi_pending = snapshot->nmi_pending;
    cpu->nmi_ready = snapshot->nmi_ready;
    cpu->prev_nmi_pending = snapshot->prev_nmi_pending;
    cpu->irq_ready = snapshot->irq_ready;
    cpu->prev_irq_ready = snapshot->prev_irq_ready;
    return true;
}

void m6502_trace(const M6502* cpu, char* out, size_t size) {
    char hex[9] = "";
    char text[20] = "";

    if (cpu->bus.peek != NULL) {
        uint8_t bytes[3] = { cpu->bus.peek(cpu->bus.context, cpu->r.pc), 0, 0 };
        const unsigned length = m6502_opcode_length(bytes[0]);

        for (unsigned i = 1; i < length; i++) {
            bytes[i] = cpu->bus.peek(cpu->bus.context, (uint16_t)(cpu->r.pc + i));
        }
        for (unsigned i = 0; i < length; i++) {
            (void)snprintf(hex + 3 * i, sizeof hex - 3 * i, "%02X%s", (unsigned)bytes[i],
                           i + 1 < length ? " " : "");
        }
        (void)m6502_disassemble(bytes, cpu->r.pc, text, sizeof text);
    }
    (void)snprintf(out, size, "%04X  %-8s  %-12s A:%02X X:%02X Y:%02X SP:%02X P:%02X CYC:%llu",
                   (unsigned)cpu->r.pc, hex, text, (unsigned)cpu->r.a, (unsigned)cpu->r.x,
                   (unsigned)cpu->r.y, (unsigned)cpu->r.sp, (unsigned)cpu->r.p,
                   (unsigned long long)cpu->cycles);
}
