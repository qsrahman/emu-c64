/*
 * Stack access and the instructions that use it or change the flow: pushes, pulls, jumps, calls,
 * returns and BRK.
 */

#include "internal.h"

/**
 * Push a value onto the stack.
 *
 * Push writes at SP and then moves it down. RDY cannot stall it, so there is nothing to report.
 *
 * @param cpu Pointer to the CPU state.
 * @param value The value to push.
 * @param cycle_out Pointer to the cycle information structure.
 */
static void push(m6502_t* cpu, uint8_t value, m6502_cycle_info_t* cycle_out) {
    m6502_write_cycle(cpu, (uint16_t)(0x0100U | cpu->regs.sp), value, M6502_ACCESS_STACK,
                      cycle_out);
    cpu->regs.sp = (uint8_t)(cpu->regs.sp - 1U);
}

/**
 * Pull a value from the stack.
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @param value Pointer to store the pulled value.
 * @return True if the pull was successful, false if it was held.
 */
static bool pull(m6502_t* cpu, m6502_cycle_info_t* cycle_out, uint8_t* value) {
    const uint8_t sp = (uint8_t)(cpu->regs.sp + 1U);

    if (!m6502_read_cycle(cpu, (uint16_t)(0x0100U | sp), M6502_ACCESS_STACK, cycle_out, value)) {
        return false;
    }
    cpu->regs.sp = sp;
    return true;
}

/**
 * Perform a dummy read for discarded cycles, either of the next instruction byte or of the stack.
 * @param cpu Pointer to the CPU state.
 * @param addr The address to read from.
 * @param access The type of access.
 * @param cycle_out Pointer to the cycle information structure.
 * @return True if the read was successful, false if it was held.
 */
static bool dummy_read(m6502_t* cpu, uint16_t addr, m6502_access_kind_t access,
                       m6502_cycle_info_t* cycle_out) {
    uint8_t discarded;

    return m6502_read_cycle(cpu, addr, access, cycle_out, &discarded);
}

/**
 * Perform a dummy read of the stack.
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to the cycle information structure.
 * @return True if the read was successful, false if it was held.
 */
static bool stack_dummy_read(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    return dummy_read(cpu, (uint16_t)(0x0100U | cpu->regs.sp), M6502_ACCESS_STACK, cycle_out);
}

/**
 * The result of a cycle that ends an instruction.
 * @param cpu Pointer to the CPU state.
 * @return M6502_TICK_INSTRUCTION_COMPLETE.
 */
static m6502_tick_result_t finish(m6502_t* cpu) {
    cpu->step = STEP_OPCODE_FETCH;
    return M6502_TICK_INSTRUCTION_COMPLETE;
}

/**
 * Get the status byte as it would be pushed onto the stack.
 *
 * The status byte as PHP and BRK push it: B and U, which are not real flags, read as 1.
 *
 * @param cpu Pointer to the CPU state.
 * @return The status byte with B and U bits set.
 */
static uint8_t pushed_status(const m6502_t* cpu) {
    return (uint8_t)(cpu->regs.p | 0x30U);
}

/* The steps of PHA and PHP. */
enum {
    PUSH_DUMMY_READ = 1, /* cycle 2 */
    PUSH_WRITE = 2       /* cycle 3, the last */
};

/**
 * Handle the PHA (Push Accumulator) and PHP (Push Processor Status) instruction sequence.
 *
 * PHA and PHP: a dummy read of the next byte, then the write.
 *
 *   Cycle  Step             What happens
 *     1                     opcode fetch (tick_fetch, not here)
 *     2    PUSH_DUMMY_READ  read at PC and drop the byte
 *     3    PUSH_WRITE       write A (PHA) or P with B and U set (PHP) at $0100 | SP; SP drops
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @return M6502_TICK_PROGRESS, M6502_TICK_INTERRUPT_COMPLETE, or M6502_TICK_INSTRUCTION_COMPLETE.
 */
m6502_tick_result_t m6502_tick_push(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    if (cpu->step == PUSH_DUMMY_READ) {
        if (dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
            cpu->step = PUSH_WRITE;
        }
        return M6502_TICK_PROGRESS;
    }
    push(cpu,
         current_op(cpu) == M6502_OP_PHA ? cpu->regs.a : pushed_status(cpu),
         cycle_out);
    return finish(cpu);
}

/* The steps of PLA and PLP. */
enum {
    PULL_DUMMY_READ = 1,       /* cycle 2 */
    PULL_STACK_DUMMY_READ = 2, /* cycle 3 */
    PULL_READ = 3              /* cycle 4, the last */
};

/**
 * Handle the PLA (Pull Accumulator) and PLP (Pull Processor Status) instruction sequence.
 *
 * PLA and PLP: dummy reads of the next byte and of the stack while SP moves, then the pull.
 *
 *   Cycle  Step                   What happens
 *     1                           opcode fetch (tick_fetch, not here)
 *     2    PULL_DUMMY_READ        read at PC and drop the byte
 *     3    PULL_STACK_DUMMY_READ  read the stack at SP and drop the byte; SP rises
 *     4    PULL_READ              read the value at $0100 | SP: PLA loads A and sets N and Z, PLP
 *                                 loads P with U set and B clear
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @return M6502_TICK_PROGRESS, M6502_TICK_INTERRUPT_COMPLETE, or M6502_TICK_INSTRUCTION_COMPLETE.
 */
m6502_tick_result_t m6502_tick_pull(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    if (cpu->step == PULL_DUMMY_READ) {
        if (dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
            cpu->step = PULL_STACK_DUMMY_READ;
        }
        return M6502_TICK_PROGRESS;
    }
    if (cpu->step == PULL_STACK_DUMMY_READ) {
        if (stack_dummy_read(cpu, cycle_out)) {
            cpu->step = PULL_READ;
        }
        return M6502_TICK_PROGRESS;
    }
    if (!pull(cpu, cycle_out, &value)) {
        return M6502_TICK_PROGRESS;
    }
    if (current_op(cpu) == M6502_OP_PLA) {
        cpu->regs.a = value;
        m6502_set_nz(cpu, value);
    } else {
        cpu->regs.p = m6502_normalized_status(value);
    }
    return finish(cpu);
}

/* The steps of JMP. */
enum {
    JUMP_FETCH_LOW = 1,        /* cycle 2 */
    JUMP_FETCH_HIGH = 2,       /* cycle 3: JMP absolute ends here */
    JUMP_READ_TARGET_LOW = 3,  /* cycle 4: JMP indirect only */
    JUMP_READ_TARGET_HIGH = 4  /* cycle 5: JMP indirect only, the last */
};

/**
 * Handle the JMP (Jump) instruction sequence.
 *
 * JMP absolute ends with the second address byte. JMP indirect uses that address as a pointer, and
 * the NMOS part does not carry into the pointer's high byte: ($10FF) reads $10FF and $1000.
 *
 *   Cycle  Step                   What happens
 *     1                           opcode fetch (tick_fetch, not here)
 *     2    JUMP_FETCH_LOW         read the low address byte into addr
 *     3    JUMP_FETCH_HIGH        read the high address byte into addr. JMP absolute then sets PC
 *                                 to addr and ends
 *     4    JUMP_READ_TARGET_LOW   JMP indirect only: read the low byte of the target at addr
 *     5    JUMP_READ_TARGET_HIGH  JMP indirect only: read the high byte at addr + 1, with no carry
 *                                 out of the low byte; PC is then the target
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @return M6502_TICK_PROGRESS, M6502_TICK_INTERRUPT_COMPLETE, or M6502_TICK_INSTRUCTION_COMPLETE.
 */
m6502_tick_result_t m6502_tick_jump(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case JUMP_FETCH_LOW:
            if (m6502_fetch_operand(cpu, cycle_out, &value)) {
                cpu->work_addr = value;
                cpu->step = JUMP_FETCH_HIGH;
            }
            break;
        case JUMP_FETCH_HIGH:
            if (!m6502_fetch_operand(cpu, cycle_out, &value)) {
                break;
            }
            cpu->work_addr = (uint16_t)(cpu->work_addr | ((uint16_t)value << 8));
            if (m6502_get_opcode_info(cpu->opcode)->mode == M6502_ADDRESSING_ABSOLUTE) {
                cpu->regs.pc = cpu->work_addr;
                return finish(cpu);
            }
            cpu->step = JUMP_READ_TARGET_LOW;
            break;
        case JUMP_READ_TARGET_LOW:
            if (m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_DATA, cycle_out, &value)) {
                cpu->carried_data = value;
                cpu->step = JUMP_READ_TARGET_HIGH;
            }
            break;
        case JUMP_READ_TARGET_HIGH:
        default: {
            const uint16_t high = (uint16_t)((cpu->work_addr & 0xFF00U) | ((cpu->work_addr + 1U) & 0x00FFU));

            if (!m6502_read_cycle(cpu, high, M6502_ACCESS_DATA, cycle_out, &value)) {
                break;
            }
            cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->carried_data);
            return finish(cpu);
        }
    }
    return M6502_TICK_PROGRESS;
}

/* The steps of JSR. */
enum {
    JSR_FETCH_TARGET_LOW = 1,  /* cycle 2 */
    JSR_STACK_DUMMY_READ = 2,  /* cycle 3 */
    JSR_PUSH_PCH = 3,          /* cycle 4 */
    JSR_PUSH_PCL = 4,          /* cycle 5 */
    JSR_FETCH_TARGET_HIGH = 5  /* cycle 6, the last */
};

/**
 * Handle the JSR (Jump to Subroutine) instruction sequence.
 *
 * JSR fetches the target's high byte only after pushing PC, so the pushed address is that of the
 * JSR's last byte. RTS adds the one back.
 *
 *   Cycle  Step                   What happens
 *     1                           opcode fetch (tick_fetch, not here)
 *     2    JSR_FETCH_TARGET_LOW   read the low byte of the target into data
 *     3    JSR_STACK_DUMMY_READ   read the stack at SP and drop the byte
 *     4    JSR_PUSH_PCH           push the high byte of PC, which is the address of the last
 *                                 operand byte
 *     5    JSR_PUSH_PCL           push the low byte of PC
 *     6    JSR_FETCH_TARGET_HIGH  read the high byte of the target; PC is the target
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @return M6502_TICK_PROGRESS, M6502_TICK_INTERRUPT_COMPLETE, or M6502_TICK_INSTRUCTION_COMPLETE.
 */
m6502_tick_result_t m6502_tick_jsr(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case JSR_FETCH_TARGET_LOW:
            if (m6502_fetch_operand(cpu, cycle_out, &value)) {
                cpu->carried_data = value;
                cpu->step = JSR_STACK_DUMMY_READ;
            }
            break;
        case JSR_STACK_DUMMY_READ:
            if (stack_dummy_read(cpu, cycle_out)) {
                cpu->step = JSR_PUSH_PCH;
            }
            break;
        case JSR_PUSH_PCH:
            push(cpu, (uint8_t)(cpu->regs.pc >> 8), cycle_out);
            cpu->step = JSR_PUSH_PCL;
            break;
        case JSR_PUSH_PCL:
            push(cpu, (uint8_t)cpu->regs.pc, cycle_out);
            cpu->step = JSR_FETCH_TARGET_HIGH;
            break;
        case JSR_FETCH_TARGET_HIGH:
        default:
            if (!m6502_fetch_operand(cpu, cycle_out, &value)) {
                break;
            }
            cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->carried_data);
            return finish(cpu);
    }
    return M6502_TICK_PROGRESS;
}

/**
 * Handle the RTS (Return from Subroutine) and RTI (Return from Interrupt) instruction sequence.
 *
 * RTS and RTI start like a pull. RTI then pulls P and PC. RTS pulls PC, reads the byte there and
 * steps past it.
 *
 *   Cycle  Step                     RTS                          RTI
 *     1                             opcode fetch (tick_fetch, not here)
 *     2    RETURN_DUMMY_READ        read at PC and drop the byte
 *     3    RETURN_STACK_DUMMY_READ  read the stack at SP and drop the byte
 *     4    RETURN_PULL_FIRST        pull PCL                     pull P
 *     5    RETURN_PULL_SECOND       pull PCH; PC is set          pull PCL
 *     6    RETURN_LAST              read at PC and drop it;      pull PCH; PC is set
 *                                   PC moves past it
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @return M6502_TICK_PROGRESS, M6502_TICK_INTERRUPT_COMPLETE, or M6502_TICK_INSTRUCTION_COMPLETE.
 */
m6502_tick_result_t m6502_tick_return(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    const bool rti = current_op(cpu) == M6502_OP_RTI;
    uint8_t value;

    switch (cpu->step) {
        case RETURN_DUMMY_READ:
            if (dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
                cpu->step = RETURN_STACK_DUMMY_READ;
            }
            break;
        case RETURN_STACK_DUMMY_READ:
            if (stack_dummy_read(cpu, cycle_out)) {
                cpu->step = RETURN_PULL_FIRST;
            }
            break;
        case RETURN_PULL_FIRST:
            if (pull(cpu, cycle_out, &value)) {
                if (rti) {
                    cpu->regs.p = m6502_normalized_status(value);
                } else {
                    cpu->carried_data = value;
                }
                cpu->step = RETURN_PULL_SECOND;
            }
            break;
        case RETURN_PULL_SECOND:
            if (pull(cpu, cycle_out, &value)) {
                if (rti) {
                    cpu->carried_data = value;
                } else {
                    cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->carried_data);
                }
                cpu->step = RETURN_LAST;
            }
            break;
        case RETURN_LAST:
        default:
            if (rti) {
                if (!pull(cpu, cycle_out, &value)) {
                    break;
                }
                cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->carried_data);
            } else {
                if (!dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
                    break;
                }
                cpu->regs.pc = (uint16_t)(cpu->regs.pc + 1U);
            }
            return finish(cpu);
    }
    return M6502_TICK_PROGRESS;
}

static void drop_nmi(m6502_t* cpu) {
    cpu->nmi_latched = false;
    cpu->nmi_last_poll = false;
}

/**
 * Handle the BRK instruction sequence.
 *
 * BRK skips the byte after it, pushes PC and then P with B set, and jumps through $FFFE with I set.
 * D is left alone. IRQ and NMI entry are the same sequence without the skip and with B clear. An
 * NMI latched by the time P is pushed takes over any of the three: they then jump through $FFFA.
 *
 *   Cycle  Step                  What happens
 *     1                          opcode fetch (m6502_tick's fetch, not here)
 *     2    BRK_DUMMY_READ        read the byte after BRK; PC moves past it for BRK only
 *     3    BRK_PUSH_PCH          push the high byte of PC
 *     4    BRK_PUSH_PCL          push the low byte of PC
 *     5    BRK_PUSH_P            push P (B set for BRK only); choose the NMI or IRQ vector
 *     6    BRK_READ_VECTOR_LOW   read the low byte of the handler's address; set I
 *     7    BRK_READ_VECTOR_HIGH  read the high byte; PC is the handler
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @return M6502_TICK_PROGRESS, M6502_TICK_INTERRUPT_COMPLETE, or M6502_TICK_INSTRUCTION_COMPLETE.
 */
m6502_tick_result_t m6502_tick_brk(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t value;

    switch (cpu->step) {
        case BRK_DUMMY_READ:
            if (dummy_read(cpu, cpu->regs.pc, M6502_ACCESS_DUMMY, cycle_out)) {
                if (!cpu->interrupt_entry) {
                    cpu->regs.pc = (uint16_t)(cpu->regs.pc + 1U);
                }
                cpu->step = BRK_PUSH_PCH;
            }
            break;
        case BRK_PUSH_PCH:
            push(cpu, (uint8_t)(cpu->regs.pc >> 8), cycle_out);
            cpu->step = BRK_PUSH_PCL;
            break;
        case BRK_PUSH_PCL:
            push(cpu, (uint8_t)cpu->regs.pc, cycle_out);
            cpu->step = BRK_PUSH_P;
            break;
        case BRK_PUSH_P:
            push(cpu, cpu->interrupt_entry ? m6502_normalized_status(cpu->regs.p) : pushed_status(cpu),
                 cycle_out);
            /* Only an NMI that had arrived before this cycle is in time. */
            cpu->work_addr = cpu->nmi_last_poll ? VECTOR_NMI : VECTOR_IRQ;
            if (cpu->nmi_last_poll) {
                drop_nmi(cpu);
            }
            cpu->step = BRK_READ_VECTOR_LOW;
            break;
        case BRK_READ_VECTOR_LOW:
            if (m6502_read_cycle(cpu, cpu->work_addr, M6502_ACCESS_VECTOR, cycle_out, &value)) {
                cpu->carried_data = value;
                cpu->regs.p |= P_I;
                cpu->step = BRK_READ_VECTOR_HIGH;
                /* A sequence going through $FFFA swallows edges up to this cycle. */
                if (cpu->work_addr == VECTOR_NMI) {
                    drop_nmi(cpu);
                }
            }
            break;
        case BRK_READ_VECTOR_HIGH:
        default:
            /*
             * An NMI edge too late for the vector counts only if the line is still asserted in the
             * first cycle here.
             */
            if (cpu->work_addr == VECTOR_IRQ && !cpu->rdy_held && !cpu->nmi) {
                drop_nmi(cpu);
            }
            if (!m6502_read_cycle(cpu, (uint16_t)(cpu->work_addr + 1U), M6502_ACCESS_VECTOR, cycle_out,
                            &value)) {
                break;
            }
            cpu->regs.pc = (uint16_t)(((uint16_t)value << 8) | cpu->carried_data);
            cpu->step = STEP_OPCODE_FETCH;
            if (cpu->interrupt_entry) {
                cpu->interrupt_entry = false;
                return M6502_TICK_INTERRUPT_COMPLETE;
            }
            return M6502_TICK_INSTRUCTION_COMPLETE;
    }
    return M6502_TICK_PROGRESS;
}
