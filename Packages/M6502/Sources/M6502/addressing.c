/*
 * The cycles of every addressing mode, from operand fetch to the access that executes the
 * instruction.
 */

#include "internal.h"

/**
 * Compute the masked address for SHX, SHY, AHX, and TAS instructions.
 *
 * The address of the write of SHX, SHY, AHX and TAS (SPECS.md 4.5): if indexing crossed a page, the
 * register ANDed with the unindexed address's high byte plus one replaces the high byte.
 *
 * @param cpu Pointer to the CPU state.
 * @return The masked address.
 */
static uint16_t masked_address(const m6502_t* cpu) {
    if (((cpu->unindexed_addr ^ cpu->work_addr) & 0xFF00U) == 0) {
        return cpu->work_addr;
    }
    const uint8_t masked = (uint8_t)(m6502_store_value(cpu) & (uint8_t)((cpu->unindexed_addr >> 8) + 1U));

    return (uint16_t)(((unsigned)masked << 8) | (cpu->work_addr & 0x00FFU));
}

/**
 * Perform the write of SHX, SHY, AHX and TAS. TAS first loads SP with A & X.
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 */
static void write_masked(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value = m6502_store_value(cpu);

    if (current_op(cpu) == M6502_OP_TAS) {
        cpu->regs.sp = value;
    }
    const uint8_t masked = (uint8_t)(value & (uint8_t)((cpu->unindexed_addr >> 8) + 1U));

    cpu->work_addr = masked_address(cpu);
    /* RDY held the read before: the addition has settled by now, and the value goes out whole. */
    m6502_write_cycle(cpu, cpu->work_addr, cpu->store_unmasked ? value : masked, M6502_ACCESS_DATA,
                      cycle_out);
    cpu->store_unmasked = false;
}

/**
 * Handle the memory access phase of an instruction.
 *
 * The cycles at the effective address in cpu->work_addr; first_step is the step of the first of them.
 * A read or a store takes one. A read-modify-write takes three: it reads the value, writes the same
 * value back while computing the new one, then writes that.
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @param first_step The step of the first cycle for this access.
 * @return The tick result indicating progress or completion.
 */
static m6502_tick_result_t tick_access(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                                       uint8_t first_step) {
    const operation_class_t kind = m6502_operation_class(cpu->opcode);
    /* A read-modify-write runs three cycles from first_step: the read, the old value written back,
     * the new value written. */
    const uint8_t write_back_step = (uint8_t)(first_step + 1U);
    const uint8_t final_write_step = (uint8_t)(first_step + 2U);
    uint8_t value;

    if (kind == OPERATION_WRITE && m6502_get_opcode_info(cpu->opcode)->unstable) {
        write_masked(cpu, cycle_out);
    } else if (kind == OPERATION_WRITE) {
        m6502_write_cycle(cpu, cpu->work_addr, m6502_store_value(cpu), M6502_ACCESS_DATA, cycle_out);
    } else if (cpu->step == first_step) {
        if (!m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_DATA, cycle_out, &value)) {
            return M6502_TICK_PROGRESS;
        }
        if (kind == OPERATION_MODIFY) {
            cpu->carried_data = value;
            cpu->step = write_back_step;
            return M6502_TICK_PROGRESS;
        }
        m6502_execute_read(cpu, value);
    } else if (cpu->step == write_back_step) {
        m6502_write_cycle(cpu, cpu->work_addr, cpu->carried_data, M6502_ACCESS_DUMMY, cycle_out);
        cpu->carried_data = m6502_execute_modify(cpu, cpu->carried_data);
        /* The chip adds later than this, so the sum's V also overwrites an SO edge of this cycle.
         */
        const m6502_operation_t op = current_op(cpu);

        if (op == M6502_OP_RRA || op == M6502_OP_ISC) {
            cpu->so_edge_pending = false;
        }
        cpu->step = final_write_step;
        return M6502_TICK_PROGRESS;
    } else {
        m6502_write_cycle(cpu, cpu->work_addr, cpu->carried_data, M6502_ACCESS_DATA, cycle_out);
    }
    cpu->step = STEP_OPCODE_FETCH;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/**
 * Fetch the next instruction operand from memory.
 *
 * Reads the next instruction byte. PC moves past it only when the cycle is not held.
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @param value Pointer to store the fetched operand.
 * @return True if the operand was successfully fetched, false if the cycle is still in progress.
 */
bool m6502_fetch_operand(m6502_t* cpu, m6502_cycle_info_t* cycle_out, uint8_t* value) {
    if (!m6502_read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_OPERAND_FETCH, cycle_out, value)) {
        return false;
    }
    cpu->regs.pc = (uint16_t)(cpu->regs.pc + UINT16_C(1));
    return true;
}

/**
 * Execute an instruction with immediate addressing mode.
 *
 * The operand is the byte after the opcode, so this one read also completes the instruction.
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_immediate(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (!m6502_fetch_operand(cpu, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    m6502_execute_read(cpu, value);
    cpu->step = STEP_OPCODE_FETCH;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/* The steps of a zero-page instruction; as for BRK, a step is one less than its cycle's number. */
enum {
    ZEROPAGE_FETCH_ADDRESS = 1, /* cycle 2 */
    ZEROPAGE_ACCESS = 2         /* cycle 3, the first of tick_access's cycles */
};

/**
 * Execute an instruction with zero-page addressing mode.
 *
 * Cycle 2 fetches the address; the high byte of a zero-page address is 0.
 *
 *   Cycle  Step                    What happens
 *     1                            opcode fetch (tick_fetch, not here)
 *     2    ZEROPAGE_FETCH_ADDRESS  read the address byte into addr
 *     3    ZEROPAGE_ACCESS         a read or a store at addr, which ends a read or a store; a
 *                                  read-modify-write reads the value
 *     4                            read-modify-write only: write the old value back
 *     5                            read-modify-write only: write the new value
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_zeropage(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step != ZEROPAGE_FETCH_ADDRESS) {
        return tick_access(cpu, cycle_out, ZEROPAGE_ACCESS);
    }
    if (m6502_fetch_operand(cpu, cycle_out, &value)) {
        cpu->work_addr = value;
        cpu->step = ZEROPAGE_ACCESS;
    }
    return M6502_TICK_PROGRESS;
}

/* The steps of a zero-page,X or ,Y instruction. */
enum {
    ZEROPAGE_INDEXED_FETCH_BASE = 1, /* cycle 2 */
    ZEROPAGE_INDEXED_DUMMY_READ = 2, /* cycle 3 */
    ZEROPAGE_INDEXED_ACCESS = 3      /* cycle 4, the first of tick_access's cycles */
};

/**
 * Execute an instruction with zero-page indexed addressing mode.
 *
 * Cycle 2 fetches the base address. Cycle 3 reads and discards the byte at that unindexed address
 * while the index is added. The result wraps within page zero and is accessed from cycle 4.
 *
 *   Cycle  Step                         What happens
 *     1                                 opcode fetch (tick_fetch, not here)
 *     2    ZEROPAGE_INDEXED_FETCH_BASE  read the base address byte into addr
 *     3    ZEROPAGE_INDEXED_DUMMY_READ  read at the base address and drop the byte; add X or Y,
 *                                       wrapping within page zero
 *     4    ZEROPAGE_INDEXED_ACCESS      a read or a store at addr, which ends a read or a store; a
 *                                       read-modify-write reads the value
 *     5                                 read-modify-write only: write the old value back
 *     6                                 read-modify-write only: write the new value
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_zeropage_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step >= ZEROPAGE_INDEXED_ACCESS) {
        return tick_access(cpu, cycle_out, ZEROPAGE_INDEXED_ACCESS);
    }
    if (cpu->step == ZEROPAGE_INDEXED_FETCH_BASE) {
        if (m6502_fetch_operand(cpu, cycle_out, &value)) {
            cpu->work_addr = value;
            cpu->step = ZEROPAGE_INDEXED_DUMMY_READ;
        }
    } else if (m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_DUMMY, cycle_out, &value)) {
        const uint8_t index =
            m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ZERO_PAGE_X ? cpu->regs.x
                                                                                     : cpu->regs.y;

        cpu->work_addr = (uint8_t)(cpu->work_addr + index);
        cpu->step = ZEROPAGE_INDEXED_ACCESS;
    }
    return M6502_TICK_PROGRESS;
}

/* The steps of an absolute instruction. */
enum {
    ABSOLUTE_FETCH_LOW = 1,  /* cycle 2 */
    ABSOLUTE_FETCH_HIGH = 2, /* cycle 3 */
    ABSOLUTE_ACCESS = 3      /* cycle 4, the first of tick_access's cycles */
};

/**
 * Execute an instruction with absolute addressing mode.
 *
 * Cycles 2 and 3 fetch the address, low byte first.
 *
 *   Cycle  Step                 What happens
 *     1                         opcode fetch (tick_fetch, not here)
 *     2    ABSOLUTE_FETCH_LOW   read the low address byte into addr
 *     3    ABSOLUTE_FETCH_HIGH  read the high address byte and add it to addr
 *     4    ABSOLUTE_ACCESS      a read or a store at addr, which ends a read or a store; a
 *                               read-modify-write reads the value
 *     5                         read-modify-write only: write the old value back
 *     6                         read-modify-write only: write the new value
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_absolute(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step >= ABSOLUTE_ACCESS) {
        return tick_access(cpu, cycle_out, ABSOLUTE_ACCESS);
    }
    if (!m6502_fetch_operand(cpu, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    if (cpu->step == ABSOLUTE_FETCH_LOW) {
        cpu->work_addr = value;
        cpu->step = ABSOLUTE_FETCH_HIGH;
    } else {
        cpu->work_addr = (uint16_t)(cpu->work_addr | ((uint16_t)value << 8));
        cpu->step = ABSOLUTE_ACCESS;
    }
    return M6502_TICK_PROGRESS;
}

/**
 * Handle the indexed access phase of an instruction.
 *
 * The end of an indexed sequence, with cpu->unindexed_addr the unindexed address and cpu->work_addr the indexed
 * one. The chip first has the index added to the low byte only, so on the cycle numbered by
 * provisional_step it is looking at the base page. A read with no carry is done right there.
 * Otherwise, and always before a write, that cycle is a discarded read and the access follows it.
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @param provisional_step The step number of the provisional access.
 * @return The tick result indicating progress or completion.
 */
static m6502_tick_result_t tick_indexed_access(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                                               uint8_t provisional_step) {
    const uint16_t provisional = (uint16_t)((cpu->unindexed_addr & 0xFF00U) | (cpu->work_addr & 0x00FFU));
    /* The step after the read at the provisional address: the access at the final one. */
    const uint8_t access_step = (uint8_t)(provisional_step + 1U);
    uint8_t discarded;

    if (cpu->step != provisional_step) {
        return tick_access(cpu, cycle_out, access_step);
    }
    if (!cpu->index_fixed && provisional == cpu->work_addr &&
        m6502_operation_class(cpu->opcode) == OPERATION_READ) {
        return tick_access(cpu, cycle_out, provisional_step);
    }
    /*
     * The chip fixes the high byte even while RDY holds this read: its repeats use the fixed
     * address, and the discarded read still has to happen once RDY is high. Before the write of
     * SHX, SHY, AHX and TAS the fixed address is already the masked one.
     */
    const bool masked_write = m6502_operation_class(cpu->opcode) == OPERATION_WRITE &&
                              m6502_get_opcode_info(cpu->opcode)->unstable;
    const uint16_t fixed = masked_write ? masked_address(cpu) : cpu->work_addr;

    if (m6502_read_cycle(cpu, cpu->index_fixed ? fixed : provisional, M6502_ACCESS_DUMMY, cycle_out,
                   &discarded)) {
        cpu->step = access_step;
        cpu->index_fixed = false;
    } else {
        cpu->index_fixed = provisional != cpu->work_addr;
        cpu->store_unmasked = true;
    }
    return M6502_TICK_PROGRESS;
}

/*
 * The steps of an absolute,X or ,Y instruction. tick_indexed_access takes it from READ on, and
 * runs the cycles after it, from step READ + 1, at the final address.
 */
enum {
    ABSOLUTE_INDEXED_FETCH_LOW = 1,  /* cycle 2 */
    ABSOLUTE_INDEXED_FETCH_HIGH = 2, /* cycle 3 */
    ABSOLUTE_INDEXED_READ = 3        /* cycle 4: a read at the address before the carry is added */
};

/**
 * Execute an instruction with absolute indexed addressing mode.
 *
 * Cycles 2 and 3 fetch the base address; tick_indexed_access does the rest from cycle 4.
 *
 *   Cycle  Step                         What happens
 *     1                                 opcode fetch (tick_fetch, not here)
 *     2    ABSOLUTE_INDEXED_FETCH_LOW   read the low base byte into base
 *     3    ABSOLUTE_INDEXED_FETCH_HIGH  read the high base byte; addr = base + X or Y
 *     4    ABSOLUTE_INDEXED_READ        read at the high byte of base and the low byte of addr.
 *                                       A read that did not cross a page ends here, as that
 *                                       address is the right one. Otherwise the byte is dropped:
 *                                       a read that crossed a page, a store and a
 *                                       read-modify-write all spend this cycle on it
 *     5    ABSOLUTE_INDEXED_READ + 1    at addr: the read after a page cross, a store, or the
 *                                       value read of a read-modify-write
 *     6                                 read-modify-write only: write the old value back
 *     7                                 read-modify-write only: write the new value
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_absolute_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step < ABSOLUTE_INDEXED_READ) {
        if (!m6502_fetch_operand(cpu, cycle_out, &value)) {
            return M6502_TICK_PROGRESS;
        }
        if (cpu->step == ABSOLUTE_INDEXED_FETCH_LOW) {
            cpu->unindexed_addr = value;
            cpu->step = ABSOLUTE_INDEXED_FETCH_HIGH;
        } else {
            const uint8_t index =
                m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ABSOLUTE_X
                    ? cpu->regs.x
                    : cpu->regs.y;

            cpu->unindexed_addr = (uint16_t)(cpu->unindexed_addr | ((uint16_t)value << 8));
            cpu->work_addr = (uint16_t)(cpu->unindexed_addr + index);
            cpu->step = ABSOLUTE_INDEXED_READ;
        }
        return M6502_TICK_PROGRESS;
    }

    return tick_indexed_access(cpu, cycle_out, ABSOLUTE_INDEXED_READ);
}

/* The steps of a (zp,X) instruction. */
enum {
    INDEXED_INDIRECT_FETCH_POINTER = 1,     /* cycle 2 */
    INDEXED_INDIRECT_DUMMY_READ = 2,        /* cycle 3 */
    INDEXED_INDIRECT_READ_ADDRESS_LOW = 3,  /* cycle 4 */
    INDEXED_INDIRECT_READ_ADDRESS_HIGH = 4, /* cycle 5 */
    INDEXED_INDIRECT_ACCESS = 5             /* cycle 6, the first of tick_access's cycles */
};

/**
 * Execute an instruction with indexed indirect addressing mode.
 *
 * (zp,X): cycle 3 discards a read of the unindexed pointer while X is added. Cycles 4 and 5 read
 * the pointer, both bytes from page zero. The access starts on cycle 6.
 *
 *   Cycle  Step                                 What happens
 *     1                                         opcode fetch (tick_fetch, not here)
 *     2    INDEXED_INDIRECT_FETCH_POINTER       read the zero-page pointer address into addr
 *     3    INDEXED_INDIRECT_DUMMY_READ          read at that address and drop the byte; add X,
 *                                               wrapping within page zero
 *     4    INDEXED_INDIRECT_READ_ADDRESS_LOW    read the low byte of the target address at addr
 *     5    INDEXED_INDIRECT_READ_ADDRESS_HIGH   read the high byte at addr + 1, wrapping within
 *                                               page zero; addr is now the target
 *     6    INDEXED_INDIRECT_ACCESS              a read or a store at addr, which ends a read or a
 *                                               store; a read-modify-write reads the value
 *     7                                         read-modify-write only: write the old value back
 *     8                                         read-modify-write only: write the new value
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_indexed_indirect(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case INDEXED_INDIRECT_FETCH_POINTER:
            if (m6502_fetch_operand(cpu, cycle_out, &value)) {
                cpu->work_addr = value;
                cpu->step = INDEXED_INDIRECT_DUMMY_READ;
            }
            break;
        case INDEXED_INDIRECT_DUMMY_READ:
            if (m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_DUMMY, cycle_out, &value)) {
                cpu->work_addr = (uint8_t)(cpu->work_addr + cpu->regs.x);
                cpu->step = INDEXED_INDIRECT_READ_ADDRESS_LOW;
            }
            break;
        case INDEXED_INDIRECT_READ_ADDRESS_LOW:
            if (m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->unindexed_addr = value;
                cpu->step = INDEXED_INDIRECT_READ_ADDRESS_HIGH;
            }
            break;
        case INDEXED_INDIRECT_READ_ADDRESS_HIGH:
            if (m6502_read_cycle(cpu, (uint8_t)(cpu->work_addr + 1U), M6502_ACCESS_DATA, cycle_out,
                                 &value)) {
                cpu->work_addr = (uint16_t)(cpu->unindexed_addr | ((uint16_t)value << 8));
                cpu->step = INDEXED_INDIRECT_ACCESS;
            }
            break;
        default:
            return tick_access(cpu, cycle_out, INDEXED_INDIRECT_ACCESS);
    }
    return M6502_TICK_PROGRESS;
}

/*
 * The steps of a (zp),Y instruction. tick_indexed_access takes it from READ on, and runs the cycles
 * after it, from step READ + 1, at the final address, as for absolute,X.
 */
enum {
    INDIRECT_INDEXED_FETCH_POINTER = 1,     /* cycle 2 */
    INDIRECT_INDEXED_READ_POINTER_LOW = 2,  /* cycle 3 */
    INDIRECT_INDEXED_READ_POINTER_HIGH = 3, /* cycle 4 */
    INDIRECT_INDEXED_READ = 4               /* cycle 5: a read at the address before the carry */
};

/**
 * Execute an instruction with indirect indexed addressing mode.
 *
 * (zp),Y: cycles 3 and 4 read the pointer from page zero, then Y is added to it.
 * tick_indexed_access does the rest from cycle 5.
 *
 *   Cycle  Step                                What happens
 *     1                                        opcode fetch (tick_fetch, not here)
 *     2    INDIRECT_INDEXED_FETCH_POINTER      read the zero-page pointer address into addr
 *     3    INDIRECT_INDEXED_READ_POINTER_LOW   read the low byte of the base address at addr
 *     4    INDIRECT_INDEXED_READ_POINTER_HIGH  read the high byte at addr + 1, wrapping within
 *                                              page zero; addr = base + Y
 *     5    INDIRECT_INDEXED_READ               as cycle 4 of absolute,X: a read that did not
 *                                              cross a page ends here; otherwise the byte is
 *                                              dropped, which a store and a read-modify-write
 *                                              always do
 *     6    INDIRECT_INDEXED_READ + 1           at addr: the read after a page cross, a store, or
 *                                              the value read of a read-modify-write
 *     7                                        read-modify-write only: write the old value back
 *     8                                        read-modify-write only: write the new value
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_indirect_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case INDIRECT_INDEXED_FETCH_POINTER:
            if (m6502_fetch_operand(cpu, cycle_out, &value)) {
                cpu->work_addr = value;
                cpu->step = INDIRECT_INDEXED_READ_POINTER_LOW;
            }
            break;
        case INDIRECT_INDEXED_READ_POINTER_LOW:
            if (m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->unindexed_addr = value;
                cpu->step = INDIRECT_INDEXED_READ_POINTER_HIGH;
            }
            break;
        case INDIRECT_INDEXED_READ_POINTER_HIGH:
            if (m6502_read_cycle(cpu, (uint8_t)(cpu->work_addr + 1U), M6502_ACCESS_DATA, cycle_out,
                                 &value)) {
                cpu->unindexed_addr = (uint16_t)(cpu->unindexed_addr | ((uint16_t)value << 8));
                cpu->work_addr = (uint16_t)(cpu->unindexed_addr + cpu->regs.y);
                cpu->step = INDIRECT_INDEXED_READ;
            }
            break;
        default:
            return tick_indexed_access(cpu, cycle_out, INDIRECT_INDEXED_READ);
    }
    return M6502_TICK_PROGRESS;
}

/**
 * Tick function for an implied or accumulator instruction.
 *
 * An implied or accumulator instruction has no operand, but the NMOS part still reads the byte
 * after the opcode and discards it, leaving PC there so that the same byte is fetched next.
 *
 *   Cycle  What happens
 *     1    opcode fetch (tick_fetch, not here)
 *     2    read at PC and drop the byte, and do the operation; the instruction ends. It has one
 *          step, 1, so there is nothing to name
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_implied(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t discarded;

    if (!m6502_read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out, &discarded)) {
        return M6502_TICK_PROGRESS;
    }
    if (m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ACCUMULATOR) {
        cpu->regs.a = m6502_execute_modify(cpu, cpu->regs.a);
    } else {
        m6502_execute_implied(cpu);
    }
    cpu->step = STEP_OPCODE_FETCH;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/**
 * Determine if a branch instruction will be taken based on the CPU flags.
 *
 * Each branch tests one flag, for set or for clear.
 *
 * @param cpu Pointer to the CPU state.
 * @return True if the branch will be taken, false otherwise.
 */
static bool branch_taken(const m6502_t* cpu) {
    switch (current_op(cpu)) {
        case M6502_OP_BPL:
            return (cpu->regs.p & P_N) == 0;
        case M6502_OP_BMI:
            return (cpu->regs.p & P_N) != 0;
        case M6502_OP_BVC:
            return (cpu->regs.p & P_V) == 0;
        case M6502_OP_BVS:
            return (cpu->regs.p & P_V) != 0;
        case M6502_OP_BCC:
            return (cpu->regs.p & P_C) == 0;
        case M6502_OP_BCS:
            return (cpu->regs.p & P_C) != 0;
        case M6502_OP_BNE:
            return (cpu->regs.p & P_Z) == 0;
        default:
            return (cpu->regs.p & P_Z) != 0; /* BEQ */
    }
}

/* The steps of a branch. */
enum {
    BRANCH_FETCH_OFFSET = 1, /* cycle 2 */
    BRANCH_ADD_OFFSET = 2,   /* cycle 3: only a taken branch gets here */
    BRANCH_FIX_PAGE = 3      /* cycle 4: only a taken branch to another page gets here */
};

/**
 * Tick function for a branch instruction.
 *
 * Cycle 2 fetches the offset and ends a branch not taken. A taken branch spends cycle 3 reading
 * the next instruction byte while it adds the offset. The offset goes into PC's low byte first, so
 * a target in another page takes a fourth cycle: a read from the wrong page while PCH is fixed.
 *
 *   Cycle  Step                 What happens
 *     1                         opcode fetch (tick_fetch, not here)
 *     2    BRANCH_FETCH_OFFSET  read the offset; a branch not taken ends here
 *     3    BRANCH_ADD_OFFSET    read at PC and drop the byte; add the signed offset to PC. A
 *                               target in the same page ends here
 *     4    BRANCH_FIX_PAGE      read at PC, which now has the right low byte and the old high
 *                               byte, and drop the byte; PC is then the target
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return The tick result indicating progress or completion.
 */
m6502_tick_result_t m6502_tick_branch(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;
    uint16_t target;

    if (cpu->step == BRANCH_FIX_PAGE) {
        if (!m6502_read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out, &value)) {
            /* Going forward, PC's high byte is fixed even while RDY holds; going back, not. */
            if (cpu->carried_data < 0x80U) {
                cpu->regs.pc = cpu->work_addr;
            }
            return M6502_TICK_PROGRESS;
        }
        /* Crossing a page polls again, and either poll is enough. */
        cpu->irq_last_poll = cpu->irq_last_poll || cpu->irq_prev_poll;
        cpu->nmi_last_poll = cpu->nmi_last_poll || cpu->nmi_prev_poll;
        cpu->regs.pc = cpu->work_addr;
        cpu->step = STEP_OPCODE_FETCH;
        return M6502_TICK_INSTRUCTION_COMPLETE;
    }

    if (cpu->step == BRANCH_FETCH_OFFSET) {
        if (!m6502_fetch_operand(cpu, cycle_out, &value)) {
            return M6502_TICK_PROGRESS;
        }
        if (!branch_taken(cpu)) {
            cpu->step = STEP_OPCODE_FETCH;
            return M6502_TICK_INSTRUCTION_COMPLETE;
        }
        cpu->carried_data = value;
        cpu->step = BRANCH_ADD_OFFSET;
        return M6502_TICK_PROGRESS;
    }

    if (!m6502_read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    /*
     * A taken branch that stays in its page acts on the sample from its first cycle, ignoring what
     * arrived during the operand fetch.
     */
    cpu->irq_last_poll = cpu->irq_prev_poll;
    cpu->nmi_last_poll = cpu->nmi_prev_poll;
    /* The offset is signed and counts from the instruction after the branch. */
    target = (uint16_t)(cpu->regs.pc + cpu->carried_data - (cpu->carried_data >= 0x80U ? 0x100 : 0));
    if ((target & 0xFF00U) != (cpu->regs.pc & 0xFF00U)) {
        cpu->work_addr = target;
        cpu->regs.pc = (uint16_t)((cpu->regs.pc & 0xFF00U) | (target & 0x00FFU));
        cpu->step = BRANCH_FIX_PAGE;
        return M6502_TICK_PROGRESS;
    }
    cpu->regs.pc = target;
    cpu->step = STEP_OPCODE_FETCH;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}
