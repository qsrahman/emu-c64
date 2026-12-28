/*
 * What each operation does to A, X, Y and the flags, decimal mode included, and which kind of
 * access an opcode makes.
 */

#include "internal.h"

/**
 * Set the N and Z flags based on a value.
 * @param cpu Pointer to the CPU state.
 * @param value The value to base the flags on.
 * @note Loads and most other results set Z and N from the value and leave every other flag alone.
 */
void m6502_set_nz(m6502_t* cpu, uint8_t value) {
    uint8_t p = (uint8_t)(cpu->regs.p & (uint8_t)~UINT8_C(0x82));

    if (value == 0) {
        p |= UINT8_C(0x02);
    }
    /* N is bit 7 of P, the same bit as the value's sign. */
    cpu->regs.p = (uint8_t)(p | (value & UINT8_C(0x80)));
}

/**
 * Perform a compare operation.
 * @param cpu Pointer to the CPU state.
 * @param reg The register value to compare.
 * @param value The value to compare against.
 * @return The result of the subtraction (reg - value).
 * @note A compare is a subtraction that keeps only the flags: C means no borrow, and N and Z come
 * from the returned difference. V and the registers are untouched, and decimal mode has no effect.
 */
static uint8_t compare(m6502_t* cpu, uint8_t reg, uint8_t value) {
    uint8_t p = (uint8_t)(cpu->regs.p & (uint8_t)~UINT8_C(0x01));

    cpu->regs.p = (uint8_t)(reg >= value ? p | UINT8_C(0x01) : p);
    return (uint8_t)(reg - value);
}

/**
 * Perform a BIT test operation.
 * @param cpu Pointer to the CPU state.
 * @param value The value to test against the accumulator.
 * @note BIT copies bits 7 and 6 of the value into N and V, but takes Z from the AND with A.
 */
static void test_bits(m6502_t* cpu, uint8_t value) {
    uint8_t p = (uint8_t)(cpu->regs.p & (uint8_t)~UINT8_C(0xC2));

    if ((cpu->regs.a & value) == 0) {
        p |= UINT8_C(0x02);
    }
    cpu->regs.p = (uint8_t)(p | (value & UINT8_C(0xC0)));
}

/**
 * Perform binary addition with carry.
 * @param cpu Pointer to the CPU state.
 * @param value The value to add to the accumulator.
 * @note V means the two inputs had the same sign and the result does not. SBC is the
 * same adder fed the complement of the value, so C then means no borrow.
 */
static void add_with_carry(m6502_t* cpu, uint8_t value) {
    const uint8_t a = cpu->regs.a;
    const unsigned sum = (unsigned)a + value + (cpu->regs.p & P_C);
    uint8_t p = (uint8_t)(cpu->regs.p & ~(P_C | P_V));

    if (sum > 0xFFU) {
        p |= P_C;
    }
    if (((a ^ sum) & (value ^ sum) & 0x80U) != 0) {
        p |= P_V;
    }
    cpu->regs.p = p;
    cpu->regs.a = (uint8_t)sum;
    m6502_set_nz(cpu, cpu->regs.a);
}

/** 
 * Whether ADC, SBC and ARR work in decimal: D is set, and the chip has decimal mode.
 * @param cpu Pointer to the CPU state.
 * @return true if decimal mode is active, false otherwise.
 */
static bool decimal_mode(const m6502_t* cpu) {
    return (cpu->regs.p & P_D) != 0 && !cpu->config.decimal_disabled;
}

/**
 * Perform decimal addition (BCD) with carry.
 * @param cpu Pointer to the CPU state.
 * @param value The value to add to the accumulator.
 * @note NMOS decimal ADC. The flags are not those of the decimal answer: Z follows the binary sum,
 * and N and V the sum after only the low digit has been adjusted. Invalid BCD digits are not
 * rejected.
 */
static void add_decimal(m6502_t* cpu, uint8_t value) {
    const unsigned a = cpu->regs.a;
    const unsigned carry = cpu->regs.p & P_C;
    unsigned low = (a & 0x0FU) + (value & 0x0FU) + carry;
    unsigned sum;
    uint8_t p = (uint8_t)(cpu->regs.p & ~(P_C | P_Z | P_V | P_N));

    if (low > 9U) {
        low = ((low + 6U) & 0x0FU) + 0x10U;
    }
    sum = (a & 0xF0U) + (value & 0xF0U) + low;
    if (((a + value + carry) & 0xFFU) == 0) {
        p |= P_Z;
    }
    p |= (uint8_t)(sum & P_N);
    if (((a ^ sum) & (value ^ sum) & 0x80U) != 0) {
        p |= P_V;
    }
    if (sum >= 0xA0U) {
        sum += 0x60U;
    }
    if (sum > 0xFFU) {
        p |= P_C;
    }
    cpu->regs.p = p;
    cpu->regs.a = (uint8_t)sum;
}

/**
 * Perform binary subtraction with carry (SBC).
 * @param cpu Pointer to the CPU state.
 * @param value The value to subtract from the accumulator.
 * @note NMOS SBC sets every flag from the binary subtraction; decimal mode only changes A.
 */
static void subtract_with_carry(m6502_t* cpu, uint8_t value) {
    const int a = cpu->regs.a;
    const int borrow = (cpu->regs.p & P_C) == 0;
    int low;
    int result;

    add_with_carry(cpu, (uint8_t)~value);
    if (!decimal_mode(cpu)) {
        return;
    }
    low = (a & 0x0F) - (value & 0x0F) - borrow;
    if (low < 0) {
        low = ((low - 6) & 0x0F) - 0x10;
    }
    result = (a & 0xF0) - (value & 0xF0) + low;
    if (result < 0) {
        result -= 0x60;
    }
    cpu->regs.a = (uint8_t)((unsigned)result & 0xFFU);
}

/**
 * Perform addition in the mode selected by the decimal flag (D).
 * @param cpu Pointer to the CPU state.
 * @param value The value to add to the accumulator.
 * @note ADC in whichever mode D selects.
 */
static void add(m6502_t* cpu, uint8_t value) {
    if (decimal_mode(cpu)) {
        add_decimal(cpu, value);
    } else {
        add_with_carry(cpu, value);
    }
}

/**
 * Perform a left shift operation.
 * @param cpu Pointer to the CPU state.
 * @param value The value to shift.
 * @param carry_in The carry input to include in the shift.
 * @return The result of the shift.
 * @note Shifts and rotates put the bit that falls off into C; N and Z come from the result.
 */
static uint8_t shift_left(m6502_t* cpu, uint8_t value, uint8_t carry_in) {
    const uint8_t result = (uint8_t)((value << 1) | carry_in);

    cpu->regs.p = (uint8_t)((cpu->regs.p & 0xFEU) | (value >> 7));
    m6502_set_nz(cpu, result);
    return result;
}

/**
 * Perform a right shift operation.
 * @param cpu Pointer to the CPU state.
 * @param value The value to shift.
 * @param carry_in The carry input to include in the shift.
 * @return The result of the shift.
 * @note Shifts and rotates put the bit that falls off into C; N and Z come from the result.
 */
static uint8_t shift_right(m6502_t* cpu, uint8_t value, uint8_t carry_in) {
    const uint8_t result = (uint8_t)((value >> 1) | (carry_in << 7));

    cpu->regs.p = (uint8_t)((cpu->regs.p & ~P_C) | (value & P_C));
    m6502_set_nz(cpu, result);
    return result;
}

/**
 * Perform the ARR instruction (AND, then ROR on A).
 * @param cpu Pointer to the CPU state.
 * @param value The value to AND with the accumulator before rotating.
 * @note C and V are taken from the adder rather than from the shift.
 */
static void and_rotate(m6502_t* cpu, uint8_t value) {
    const uint8_t anded = (uint8_t)(cpu->regs.a & value);
    uint8_t result = shift_right(cpu, anded, cpu->regs.p & P_C); /* N and Z are final here */
    uint8_t p = (uint8_t)(cpu->regs.p & ~(P_C | P_V));

    if (!decimal_mode(cpu)) {
        p |= (uint8_t)((result >> 6) & 0x01U);                    /* C is bit 6 */
        p |= (uint8_t)((result ^ ((unsigned)result << 1)) & P_V); /* V is bit 6 xor bit 5 */
    } else {
        /* Decimal mode corrects each digit by looking at the value before the rotate. */
        p |= (uint8_t)((anded ^ result) & P_V);
        if ((anded & 0x0FU) + (anded & 0x01U) > 5U) {
            result = (uint8_t)((result & 0xF0U) | ((result + 6U) & 0x0FU));
        }
        if ((anded & 0xF0U) + (anded & 0x10U) > 0x50U) {
            p |= P_C;
            result = (uint8_t)(result + 0x60U);
        }
    }
    cpu->regs.p = p;
    cpu->regs.a = result;
}

/**
 * Execute the instruction with the value that has been read.
 *
 * What an instruction does with the value it has read. The addressing sequence is separate.
 *
 * @param cpu Pointer to the CPU state.
 * @param value The value that has been read from memory.
 */
void m6502_execute_read(m6502_t* cpu, uint8_t value) {
    switch (current_op(cpu)) {
        case M6502_OP_LDA:
            cpu->regs.a = value;
            break;
        case M6502_OP_LDX:
            cpu->regs.x = value;
            break;
        case M6502_OP_LDY:
            cpu->regs.y = value;
            break;
        case M6502_OP_AND:
            value &= cpu->regs.a;
            cpu->regs.a = value;
            break;
        case M6502_OP_ORA:
            value |= cpu->regs.a;
            cpu->regs.a = value;
            break;
        case M6502_OP_EOR:
            value ^= cpu->regs.a;
            cpu->regs.a = value;
            break;
        case M6502_OP_CMP:
            value = compare(cpu, cpu->regs.a, value);
            break;
        case M6502_OP_CPX:
            value = compare(cpu, cpu->regs.x, value);
            break;
        case M6502_OP_CPY:
            value = compare(cpu, cpu->regs.y, value);
            break;
        case M6502_OP_BIT:
            test_bits(cpu, value);
            return;
        case M6502_OP_ADC:
            add(cpu, value);
            return;
        case M6502_OP_SBC:
        case M6502_OP_USBC:
            subtract_with_carry(cpu, value);
            return;
        case M6502_OP_LAX:
            cpu->regs.a = value;
            cpu->regs.x = value;
            break;
        case M6502_OP_ANC:
            value &= cpu->regs.a;
            cpu->regs.a = value;
            cpu->regs.p = (uint8_t)((cpu->regs.p & 0xFEU) | (value >> 7)); /* C copies N */
            break;
        case M6502_OP_ALR:
            cpu->regs.a = shift_right(cpu, cpu->regs.a & value, 0);
            return;
        case M6502_OP_ARR:
            and_rotate(cpu, value);
            return;
        case M6502_OP_AXS:
            /* A compare of A & X that keeps the difference. */
            value = compare(cpu, cpu->regs.a & cpu->regs.x, value);
            cpu->regs.x = value;
            break;
        /* The unstable reads follow the canonical profile of SPECS.md 4.5. */
        case M6502_OP_XAA:
            value &= (uint8_t)((cpu->regs.a | cpu->config.unstable_magic) & cpu->regs.x);
            cpu->regs.a = value;
            break;
        case M6502_OP_LXA:
            value &= (uint8_t)(cpu->regs.a | cpu->config.unstable_magic);
            cpu->regs.a = value;
            cpu->regs.x = value;
            break;
        case M6502_OP_LAS:
            value &= cpu->regs.sp;
            cpu->regs.a = value;
            cpu->regs.x = value;
            cpu->regs.sp = value;
            break;
        default:
            return;
    }
    m6502_set_nz(cpu, value);
}

/**
 * Determine the value to store for a given instruction.
 * @param cpu Pointer to the CPU state.
 * @return The value to store in memory.
 */
uint8_t m6502_store_value(const m6502_t* cpu) {
    switch (current_op(cpu)) {
        case M6502_OP_STX:
        case M6502_OP_SHX:
            return cpu->regs.x;
        case M6502_OP_STY:
        case M6502_OP_SHY:
            return cpu->regs.y;
        case M6502_OP_SAX:
        case M6502_OP_AHX:
        case M6502_OP_TAS:
            return (uint8_t)(cpu->regs.a & cpu->regs.x);
        default:
            return cpu->regs.a; /* STA */
    }
}

/**
 * Execute a read-modify-write instruction on the given value.
 *
 * What a read-modify-write instruction makes of the old value.
 *
 * @param cpu Pointer to the CPU state.
 * @param value The value read from memory.
 * @return The modified value to write back to memory.
 */
uint8_t m6502_execute_modify(m6502_t* cpu, uint8_t value) {
    const uint8_t carry = cpu->regs.p & P_C;

    switch (current_op(cpu)) {
        case M6502_OP_ASL:
            return shift_left(cpu, value, 0);
        case M6502_OP_LSR:
            return shift_right(cpu, value, 0);
        case M6502_OP_ROL:
            return shift_left(cpu, value, carry);
        case M6502_OP_ROR:
            return shift_right(cpu, value, carry);
        case M6502_OP_SLO:
            /* ASL on memory, then ORA of the result: N and Z follow A, C the shift. */
            value = shift_left(cpu, value, 0);
            cpu->regs.a |= value;
            m6502_set_nz(cpu, cpu->regs.a);
            return value;
        case M6502_OP_RLA:
            /* ROL on memory, then AND with the result, flags as for SLO. */
            value = shift_left(cpu, value, carry);
            cpu->regs.a &= value;
            m6502_set_nz(cpu, cpu->regs.a);
            return value;
        case M6502_OP_SRE:
            /* LSR on memory, then EOR of the result. */
            value = shift_right(cpu, value, 0);
            cpu->regs.a ^= value;
            m6502_set_nz(cpu, cpu->regs.a);
            return value;
        case M6502_OP_RRA:
            /* ROR on memory, then ADC of the result: the bit rotated out is the carry in. */
            value = shift_right(cpu, value, carry);
            add(cpu, value);
            return value;
        case M6502_OP_DCP:
            /* DEC on memory, then CMP with the result. */
            value = (uint8_t)(value - 1U);
            m6502_set_nz(cpu, compare(cpu, cpu->regs.a, value));
            return value;
        case M6502_OP_ISC:
            /* INC on memory, then SBC of the result. */
            value = (uint8_t)(value + 1U);
            subtract_with_carry(cpu, value);
            return value;
        case M6502_OP_INC:
            value = (uint8_t)(value + 1U);
            break;
        default: /* DEC */
            value = (uint8_t)(value - 1U);
            break;
    }
    m6502_set_nz(cpu, value);
    return value;
}

/* What an instruction does at its effective address, whichever way it got the address. */

/**
 * Classify the operation type of an instruction based on its opcode.
 * @param opcode The opcode of the instruction.
 * @return The operation class (read, write, or modify).
 */
operation_class_t m6502_operation_class(uint8_t opcode) {
    switch (m6502_get_opcode_info(opcode)->op) {
        case M6502_OP_STA:
        case M6502_OP_STX:
        case M6502_OP_STY:
        case M6502_OP_SAX:
        case M6502_OP_SHX:
        case M6502_OP_SHY:
        case M6502_OP_AHX:
        case M6502_OP_TAS:
            return OPERATION_WRITE;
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
            return OPERATION_MODIFY;
        default:
            return OPERATION_READ;
    }
}

/**
 * Execute an instruction with implied addressing mode.
 *
 * The instructions with no operand, other than the stack and interrupt ones.
 *
 * @param cpu Pointer to the CPU state.
 */
void m6502_execute_implied(m6502_t* cpu) {
    m6502_registers_t* regs = &cpu->regs;

    switch (current_op(cpu)) {
        case M6502_OP_TAX:
            m6502_set_nz(cpu, regs->x = regs->a);
            break;
        case M6502_OP_TAY:
            m6502_set_nz(cpu, regs->y = regs->a);
            break;
        case M6502_OP_TXA:
            m6502_set_nz(cpu, regs->a = regs->x);
            break;
        case M6502_OP_TYA:
            m6502_set_nz(cpu, regs->a = regs->y);
            break;
        case M6502_OP_TSX:
            m6502_set_nz(cpu, regs->x = regs->sp);
            break;
        case M6502_OP_TXS:
            regs->sp = regs->x; /* The one transfer that leaves the flags alone. */
            break;
        case M6502_OP_INX:
            m6502_set_nz(cpu, ++regs->x);
            break;
        case M6502_OP_INY:
            m6502_set_nz(cpu, ++regs->y);
            break;
        case M6502_OP_DEX:
            m6502_set_nz(cpu, --regs->x);
            break;
        case M6502_OP_DEY:
            m6502_set_nz(cpu, --regs->y);
            break;
        case M6502_OP_CLC:
            regs->p = (uint8_t)(regs->p & ~P_C);
            break;
        case M6502_OP_SEC:
            regs->p |= P_C;
            break;
        case M6502_OP_CLI:
            regs->p = (uint8_t)(regs->p & ~P_I);
            break;
        case M6502_OP_SEI:
            regs->p |= P_I;
            break;
        case M6502_OP_CLD:
            regs->p = (uint8_t)(regs->p & ~P_D);
            break;
        case M6502_OP_SED:
            regs->p |= P_D;
            break;
        case M6502_OP_CLV:
            regs->p = (uint8_t)(regs->p & ~P_V);
            break;
        default:
            break; /* NOP */
    }
}
