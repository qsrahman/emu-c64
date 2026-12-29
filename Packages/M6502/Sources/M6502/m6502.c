/*
 * The cycle engine: start-up, bus access, fetch, reset and JAM, interrupts and stepping, plus the
 * public input-line and register functions, which read or set the CPU's fields and make no bus
 * access.
 */

#include "internal.h"

/* CLI and SEI, whose I change poll_interrupts treats specially while RDY holds them. */
#define OPCODE_CLI 0x58U
#define OPCODE_SEI 0x78U

/* The reset vector; the low byte is here and the high byte follows. */
#define VECTOR_RESET UINT16_C(0xFFFC)

/**
 * Initialize the 6502 CPU state.
 * @param cpu Pointer to the CPU state to initialize.
 * @param bus Pointer to the bus interface.
 * @param config Optional configuration for the CPU.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_init(m6502_t* cpu, const m6502_bus_t* bus, const m6502_config_t* config) {
    if (cpu == NULL || bus == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    if (bus->read == NULL || bus->write == NULL) {
        return M6502_ERROR_INVALID_BUS;
    }

    /* The literal is built before assignment, so bus and config may point into *cpu. */
    *cpu = (m6502_t){
        .bus = *bus,
        .config.unstable_magic =
            config == NULL ? M6502_DEFAULT_UNSTABLE_MAGIC : config->unstable_magic,
        .config.quiet_held_reads = config != NULL && config->quiet_held_reads,
        .config.decimal_disabled = config != NULL && config->decimal_disabled,
        .regs.p = P_U | P_I,
        .rdy = true,
        .initialized = true,
    };
    return M6502_OK;
}

/**
 * Validate that the CPU is properly initialized.
 * @param cpu Pointer to the CPU state.
 * @return M6502_OK if valid, or an error code otherwise.
 */
m6502_error_t m6502_validate_cpu(const m6502_t* cpu) {
    if (cpu == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    if (!cpu->initialized) {
        return M6502_ERROR_NOT_INITIALIZED;
    }
    return M6502_OK;
}

/**
 * Validate a CPU call that requires an output pointer.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to the output location.
 * @return M6502_OK if valid, or an error code otherwise.
 * @note A null output pointer is reported before the CPU is examined.
 */
m6502_error_t m6502_validate_call(const m6502_t* cpu, const void* out) {
    return out == NULL ? M6502_ERROR_NULL_ARGUMENT : m6502_validate_cpu(cpu);
}

/**
 * Reset the 6502 CPU to its initial state.
 * @param cpu Pointer to the CPU state.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_reset(m6502_t* cpu) {
    m6502_error_t error = m6502_validate_cpu(cpu);

    if (error != M6502_OK) {
        return error;
    }

    // Registers keep their values and the input lines stay as the host is driving them.
    cpu->jammed = false;
    cpu->index_fixed = false;
    cpu->store_unmasked = false;
    cpu->rdy_held = false;
    cpu->so_edge_blocked = false;
    cpu->interrupt_entry = false;
    cpu->irq_last_poll = false;
    cpu->irq_prev_poll = false;
    cpu->nmi_last_poll = false;
    cpu->nmi_prev_poll = false;
    cpu->reset_pending = true;
    cpu->nmi_latched = false;
    cpu->work_addr = 0;
    cpu->unindexed_addr = 0;
    cpu->opcode = 0;
    cpu->step = STEP_OPCODE_FETCH;
    cpu->carried_data = 0;

    return M6502_OK;
}

/**
 * Normalize the status register for reading.
 * @param status The raw status register value.
 * @return The normalized status register value.
 * @note The U (bit 5) always reads as 1. The B (bit 4) is not a register bit; it exists only in
 *     pushed copies.
 */
uint8_t m6502_normalized_status(uint8_t status) {
    return (uint8_t)((status | P_U) & ~P_B);
}

/**
 * Perform a read cycle on the 6502 bus.
 * @param cpu Pointer to the CPU state.
 * @param addr The address to read from.
 * @param access The kind of access being performed.
 * @param cycle_out Optional pointer to receive cycle information.
 * @param data Pointer to receive the read data.
 * @return True if the cycle completed, false if it was held.
 * @note A held read still reaches the bus: an NMOS 6502 stalled by RDY repeats the access. Returns
 * false for a held cycle, and the caller must then change nothing so that the next tick reads
 * again.
 */
bool m6502_read_cycle(m6502_t* cpu, uint16_t addr, m6502_access_kind_t access,
                       m6502_cycle_info_t* cycle_out, uint8_t* data) {
    /* A quiet CPU makes no access in a held cycle; the caller ignores the data of one anyway. */
    *data = cpu->rdy || !cpu->config.quiet_held_reads
                ? cpu->bus.read(cpu->bus.context, addr, access)
                : UINT8_C(0);

    cpu->cycles += UINT64_C(1);
    cpu->rdy_held = !cpu->rdy;
    if (cycle_out != NULL) {
        *cycle_out = (m6502_cycle_info_t){
            .cycle = cpu->cycles,
            .addr = addr,
            .data = *data,
            .rw = M6502_BUS_READ,
            .access = access,
            .sync = access == M6502_ACCESS_OPCODE_FETCH,
            .held = !cpu->rdy,
        };
    }
    return cpu->rdy;
}

/**
 * Perform a write cycle on the 6502 bus.
 * @param cpu Pointer to the CPU state.
 * @param addr The address to write to.
 * @param data The data to write.
 * @param access The kind of access being performed.
 * @param cycle_out Optional pointer to receive cycle information.
 * @note RDY does not stall writes: an NMOS 6502 only waits on a read.
 */
void m6502_write_cycle(m6502_t* cpu, uint16_t addr, uint8_t data, m6502_access_kind_t access,
                        m6502_cycle_info_t* cycle_out) {
    cpu->bus.write(cpu->bus.context, addr, data, access);

    cpu->cycles += UINT64_C(1);
    cpu->rdy_held = false;
    if (cycle_out != NULL) {
        *cycle_out = (m6502_cycle_info_t){
            .cycle = cpu->cycles,
            .addr = addr,
            .data = data,
            .rw = M6502_BUS_WRITE,
            .access = access,
        };
    }
}

/**
 * Handle the NMOS 6502 RESET sequence.
 *
 *   Cycle  Step                    Reads from    Effect
 *     1    RESET_READ_PC_1         PC            I is set, before the read
 *     2    RESET_READ_PC_2         PC
 *     3    RESET_READ_STACK_1      $0100 | SP    SP - 1
 *     4    RESET_READ_STACK_2      $0100 | SP    SP - 1
 *     5    RESET_READ_STACK_3      $0100 | SP    SP - 1
 *     6    RESET_READ_VECTOR_LOW   $FFFC         the low byte is kept
 *     7    RESET_READ_VECTOR_HIGH  $FFFD         PC is loaded; reset is done
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Optional pointer to receive cycle information.
 * @return The result of the tick, indicating progress or completion.
 * @note NMOS RESET is the interrupt entry sequence with writes suppressed, which is why it reads
 * the stack and still moves SP down by three.
 */
static m6502_tick_result_t tick_reset(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    m6502_access_kind_t access;
    uint16_t addr;
    uint8_t data;
    uint8_t step = cpu->step;

    if (step <= RESET_READ_PC_2) {
        addr = cpu->regs.pc;
        access = M6502_ACCESS_DUMMY;
    } else if (step <= RESET_READ_STACK_3) {
        addr = (uint16_t)(UINT16_C(0x0100) | cpu->regs.sp);
        access = M6502_ACCESS_STACK;
    } else {
        addr = step == RESET_READ_VECTOR_LOW ? VECTOR_RESET : (uint16_t)(VECTOR_RESET + 1U);
        access = M6502_ACCESS_VECTOR;
    }

    /* I is set by the first reset tick, even one that RDY holds (SPECS 6.4). */
    if (step == RESET_READ_PC_1) {
        cpu->regs.p = m6502_normalized_status((uint8_t)(cpu->regs.p | P_I));
    }

    if (!m6502_read_cycle(cpu, addr, access, cycle_out, &data)) {
        return M6502_TICK_PROGRESS;
    }

    if (step >= RESET_READ_STACK_1 && step <= RESET_READ_STACK_3) {
        cpu->regs.sp = (uint8_t)(cpu->regs.sp - UINT8_C(1));
    } else if (step == RESET_READ_VECTOR_LOW) {
        /* PC changes only once both vector bytes have arrived. */
        cpu->work_addr = data;
    } else if (step == RESET_READ_VECTOR_HIGH) {
        cpu->regs.pc = (uint16_t)(((uint16_t)data << 8) | cpu->work_addr);
        cpu->reset_pending = false;
        cpu->step = STEP_OPCODE_FETCH;
        return M6502_TICK_RESET_COMPLETE;
    }

    cpu->step = (uint8_t)(step + 1U);
    return M6502_TICK_PROGRESS;
}

/**
 * Tick the CPU when it is jammed.
 *
 * A jammed CPU only reads, until reset: the byte after the opcode, then $FFFF, $FFFE twice and
 * $FFFF from then on (SPECS.md 10.7). step stops at the last of these.
 *
 *   Step             Reads from
 *   JAM_READ_NEXT    PC (the byte after the KIL; PC does not move)
 *   JAM_READ_FFFF_1  $FFFF
 *   JAM_READ_FFFE_1  $FFFE
 *   JAM_READ_FFFE_2  $FFFE
 *   JAM_READ_FFFF_2  $FFFF, every cycle from here on
 *
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Optional pointer to receive cycle information.
 * @return The result of the tick, indicating the CPU remains jammed.
 * @note cpu->step counts the completed cycles of the instruction in progress; 0 means fetch next.
 */
static m6502_tick_result_t tick_jam(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    const uint16_t addr = cpu->step == JAM_READ_NEXT ? cpu->regs.pc
                          : cpu->step == JAM_READ_FFFE_1 || cpu->step == JAM_READ_FFFE_2
                              ? UINT16_C(0xFFFE)
                              : UINT16_C(0xFFFF);
    uint8_t discarded;

    if (m6502_read_cycle(cpu, addr, M6502_ACCESS_JAM, cycle_out, &discarded) &&
        cpu->step < JAM_READ_FFFF_2) {
        cpu->step = (uint8_t)(cpu->step + 1U);
    }
    return M6502_TICK_JAMMED;
}

/**
 * Tick the CPU when it is fetching an opcode.
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Optional pointer to receive cycle information.
 * @return The result of the tick, indicating progress or completion.
 */
static m6502_tick_result_t tick_fetch(m6502_t* cpu, m6502_cycle_info_t* cycle_out) {
    uint8_t opcode;

    if (m6502_read_cycle(cpu, cpu->regs.pc, M6502_ACCESS_OPCODE_FETCH, cycle_out, &opcode)) {
        /* A due interrupt discards the opcode, leaves PC on it and runs BRK's sequence. */
        if (cpu->irq_prev_poll || cpu->nmi_prev_poll) {
            cpu->interrupt_entry = true;
            cpu->opcode = OPCODE_BRK;
            cpu->step = BRK_DUMMY_READ;
            return M6502_TICK_PROGRESS;
        }
        cpu->opcode = opcode;
        cpu->store_unmasked = false;
        cpu->regs.pc = (uint16_t)(cpu->regs.pc + UINT16_C(1));
        cpu->step = STEP_AFTER_FETCH;
        if (m6502_get_opcode_info(opcode)->op == M6502_OP_KIL) {
            cpu->jammed = true;
            return M6502_TICK_JAMMED;
        }
    }
    return M6502_TICK_PROGRESS;
}

/**
 * Sample the interrupt inputs at the end of a cycle.
 *
 * The next fetch acts on the sample from the second-to-last cycle of an instruction, taken with I
 * as it was then, which is why CLI, SEI and PLP take effect one instruction late and RTI at once.
 *
 * @param cpu Pointer to the CPU state.
 */
static void poll_interrupts(m6502_t* cpu) {
    bool masked = (cpu->regs.p & P_I) != 0;

    if (!cpu->rdy_held) {
        cpu->irq_prev_poll = cpu->irq_last_poll;
        cpu->nmi_prev_poll = cpu->nmi_last_poll;
    } else if (cpu->step == STEP_AFTER_FETCH && cpu->opcode == OPCODE_CLI) {
        /* CLI and SEI have nothing to wait for in cycle 2, so I changes while they are held. */
        masked = false;
    } else if (cpu->step == STEP_AFTER_FETCH && cpu->opcode == OPCODE_SEI) {
        cpu->nmi_last_poll = cpu->nmi_latched;
        return;
    }
    /* A held cycle can add to what was seen but does not take it back. */
    cpu->irq_last_poll = (cpu->rdy_held && cpu->irq_last_poll) || (cpu->irq && !masked);
    cpu->nmi_last_poll = (cpu->rdy_held && cpu->nmi_last_poll) || cpu->nmi_latched;
    /*
     * NMI is not seen in cycles 5 and 6 of BRK, IRQ and NMI, so the handler's first instruction
     * runs. A held cycle 7 is seen again. This runs after the cycle, so step is already that of the
     * next one: the vector reads are what follows cycles 5 and 6.
     */
    if (cpu->opcode == OPCODE_BRK &&
        (cpu->step == BRK_READ_VECTOR_LOW || (cpu->step == BRK_READ_VECTOR_HIGH && !cpu->rdy_held))) {
        cpu->nmi_last_poll = false;
    }
}

/**
 * Run the work of one cycle: reset, JAM, fetch, or the next cycle of the instruction in progress.
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Optional pointer to receive cycle information.
 * @param result_out Pointer to store the result of the cycle.
 * @return M6502_OK on success, or M6502_ERROR_INVALID_STATE for a corrupted step or mode.
 */
static m6502_error_t run_cycle(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                               m6502_tick_result_t* result_out) {
    if (cpu->reset_pending) {
        if (cpu->step > RESET_READ_VECTOR_HIGH) {
            return M6502_ERROR_INVALID_STATE;
        }
        *result_out = tick_reset(cpu, cycle_out);
        return M6502_OK;
    }

    if (cpu->jammed) {
        *result_out = tick_jam(cpu, cycle_out);
        return M6502_OK;
    }

    if (cpu->step == STEP_OPCODE_FETCH) {
        *result_out = tick_fetch(cpu, cycle_out);
        return M6502_OK;
    }

    const m6502_opcode_info_t* info = m6502_get_opcode_info(cpu->opcode);

    /* The opcode has no such cycle, so the sequences below would take it for their last. */
    if (cpu->step >= info->max_cycles) {
        return M6502_ERROR_INVALID_STATE;
    }

    /*
     * The stack and control-flow operations have sequences of their own; every other operation
     * follows from its addressing mode.
     */
    switch (info->op) {
        case M6502_OP_BRK:
            *result_out = m6502_tick_brk(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_JSR:
            *result_out = m6502_tick_jsr(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_RTI:
        case M6502_OP_RTS:
            *result_out = m6502_tick_return(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_JMP:
            *result_out = m6502_tick_jump(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_PHA:
        case M6502_OP_PHP:
            *result_out = m6502_tick_push(cpu, cycle_out);
            return M6502_OK;
        case M6502_OP_PLA:
        case M6502_OP_PLP:
            *result_out = m6502_tick_pull(cpu, cycle_out);
            return M6502_OK;
        default:
            break;
    }
    switch (info->mode) {
        case M6502_ADDRESSING_IMPLIED:
        case M6502_ADDRESSING_ACCUMULATOR:
            *result_out = m6502_tick_implied(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_IMMEDIATE:
            *result_out = m6502_tick_immediate(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ZERO_PAGE:
            *result_out = m6502_tick_zeropage(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_X:
        case M6502_ADDRESSING_ZERO_PAGE_Y:
            *result_out = m6502_tick_zeropage_indexed(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ABSOLUTE:
            *result_out = m6502_tick_absolute(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_ABSOLUTE_X:
        case M6502_ADDRESSING_ABSOLUTE_Y:
            *result_out = m6502_tick_absolute_indexed(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_INDEXED_INDIRECT:
            *result_out = m6502_tick_indexed_indirect(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_INDIRECT_INDEXED:
            *result_out = m6502_tick_indirect_indexed(cpu, cycle_out);
            break;
        case M6502_ADDRESSING_RELATIVE:
            *result_out = m6502_tick_branch(cpu, cycle_out);
            break;
        default:
            return M6502_ERROR_INVALID_STATE; /* INDIRECT is JMP only */
    }
    return M6502_OK;
}

/**
 * Apply the SO (Set Overflow) edge logic.
 *
 * Sets V for an SO edge, after the cycle's own work, so the next cycle is the first to see it. An
 * instruction that writes V wins over an edge in the cycle of its write, and ADC, SBC and CLV also
 * over one in the first cycle of the next opcode fetch. CLV goes on winning while RDY holds that
 * fetch, up to and including the cycle that completes it. Measured on the perfect6502 netlist.
 *
 * @param cpu Pointer to the CPU state.
 */
static void apply_so(m6502_t* cpu) {
    const m6502_operation_t op = current_op(cpu);
    const bool done = !cpu->rdy_held && cpu->step == STEP_OPCODE_FETCH;
    const bool arithmetic =
        done &&
        (op == M6502_OP_ADC || op == M6502_OP_SBC || op == M6502_OP_CLV || op == M6502_OP_RRA ||
         op == M6502_OP_ISC || op == M6502_OP_USBC || op == M6502_OP_ARR);
    const bool wrote = arithmetic || (done && (op == M6502_OP_BIT || op == M6502_OP_PLP)) ||
                       (!cpu->rdy_held && cpu->step == RETURN_PULL_SECOND && op == M6502_OP_RTI);

    if (cpu->so_edge_pending && !wrote && !cpu->so_edge_blocked) {
        cpu->regs.p |= P_V;
    }
    cpu->so_edge_pending = false;
    cpu->so_edge_blocked = arithmetic || (cpu->so_edge_blocked && cpu->rdy_held && op == M6502_OP_CLV);
}

/**
 * Execute a single CPU cycle.
 * @param cpu Pointer to the CPU state.
 * @param cycle_out Pointer to store cycle information.
 * @param result_out Pointer to store the result of the tick.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_tick(m6502_t* cpu, m6502_cycle_info_t* cycle_out,
                         m6502_tick_result_t* result_out) {
    m6502_error_t error = m6502_validate_call(cpu, result_out);

    if (error != M6502_OK) {
        return error;
    }
    error = run_cycle(cpu, cycle_out, result_out);
    if (error != M6502_OK) {
        return error;
    }
    apply_so(cpu);
    if (cpu->reset_pending) {
        return M6502_OK;
    }
    poll_interrupts(cpu);
    return M6502_OK;
}

/**
 * Step the CPU through a single instruction.
 * @param cpu Pointer to the CPU state.
 * @param result_out Pointer to store the result of the step.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_step_instruction(m6502_t* cpu, m6502_step_result_t* result_out) {
    m6502_step_result_t result = { 0 };
    m6502_tick_result_t tick = M6502_TICK_PROGRESS;
    m6502_error_t error = m6502_validate_call(cpu, result_out);

    if (error != M6502_OK) {
        return error;
    }

    /* A jammed CPU never reaches another boundary, so report it without clocking the bus. */
    if (cpu->jammed) {
        tick = M6502_TICK_JAMMED;
    }
    while (tick == M6502_TICK_PROGRESS) {
        error = m6502_tick(cpu, NULL, &tick);
        if (error != M6502_OK) {
            return error;
        }
        ++result.cycles;
    }

    if (tick == M6502_TICK_JAMMED) {
        result.outcome = M6502_STEP_JAMMED;
    } else if (tick == M6502_TICK_RESET_COMPLETE || tick == M6502_TICK_INTERRUPT_COMPLETE) {
        result.outcome = M6502_STEP_INTERRUPT_COMPLETE;
    } else {
        result.outcome = M6502_STEP_INSTRUCTION_COMPLETE;
    }
    *result_out = result;
    return M6502_OK;
}

/**
 * Run the CPU for a specified number of cycles.
 * @param cpu Pointer to the CPU state.
 * @param budget Number of cycles to run.
 * @param cycles_out Pointer to store the number of cycles actually run.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_run(m6502_t* cpu, uint64_t budget, uint64_t* cycles_out) {
    m6502_tick_result_t tick;
    uint64_t i;
    /* Checked here too: a zero budget never reaches m6502_tick. */
    m6502_error_t error = m6502_validate_call(cpu, cycles_out);

    if (error != M6502_OK) {
        return error;
    }

    for (i = 0; i < budget; ++i) {
        error = m6502_tick(cpu, NULL, &tick);
        if (error != M6502_OK) {
            return error;
        }
    }
    *cycles_out = budget;
    return M6502_OK;
}

/**
 * Run cycles until a callback asks to stop or the budget is used up.
 * @param cpu Pointer to the CPU state.
 * @param budget The most cycles to run.
 * @param stop Called after each cycle; returning true ends the run.
 * @param context Passed to stop.
 * @param cycles_out Receives the number of cycles run.
 * @param stopped_out Receives whether stop ended the run.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_run_until(m6502_t* cpu, uint64_t budget, m6502_stop_fn stop, void* context,
                              uint64_t* cycles_out, bool* stopped_out) {
    m6502_cycle_info_t cycle;
    m6502_tick_result_t tick;
    uint64_t i;
    m6502_error_t error = m6502_validate_call(cpu, cycles_out);

    if (error != M6502_OK) {
        return error;
    }
    if (stop == NULL || stopped_out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }

    for (i = 0; i < budget;) {
        error = m6502_tick(cpu, &cycle, &tick);
        if (error != M6502_OK) {
            return error;
        }
        ++i;
        if (stop(context, &cycle, tick)) {
            *cycles_out = i;
            *stopped_out = true;
            return M6502_OK;
        }
    }
    *cycles_out = budget;
    *stopped_out = false;
    return M6502_OK;
}

/**
 * Set the state of the IRQ (Interrupt Request) line.
 * @param cpu Pointer to the CPU state.
 * @param asserted True if the line is asserted, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_irq_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    cpu->irq = asserted;
    return M6502_OK;
}

/**
 * Set the state of the NMI (Non-Maskable Interrupt) line.
 * @param cpu Pointer to the CPU state.
 * @param asserted True if the line is asserted, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_nmi_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }

    /* NMI is edge-triggered. An edge before reset's seventh cycle is dropped (SPECS 11.2). */
    if (asserted && !cpu->nmi && !(cpu->reset_pending && cpu->step < RESET_READ_VECTOR_HIGH)) {
        cpu->nmi_latched = true;
    }
    cpu->nmi = asserted;
    return M6502_OK;
}

/**
 * Set the state of the RDY (Ready) line.
 * @param cpu Pointer to the CPU state.
 * @param ready True if the CPU is ready, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_rdy_line(m6502_t* cpu, bool ready) {
    m6502_error_t error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    cpu->rdy = ready;
    return M6502_OK;
}

/**
 * Set the state of the SO (Set Overflow) line.
 * @param cpu Pointer to the CPU state.
 * @param asserted True if the line is asserted, false otherwise.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_so_line(m6502_t* cpu, bool asserted) {
    m6502_error_t error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    /* Asserted is the low level of the pin, so becoming asserted is its falling edge. */
    if (asserted && !cpu->so) {
        cpu->so_edge_pending = true;
    }
    cpu->so = asserted;
    return M6502_OK;
}

/**
 * Get the current CPU registers.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to the structure to store the registers.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_registers(const m6502_t* cpu, m6502_registers_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->regs;
    out->p = m6502_normalized_status(out->p);
    return M6502_OK;
}

/**
 * Set the registers where an instruction has ended.
 * @param cpu Pointer to the CPU state.
 * @param regs The new registers. U and B of P are normalized, as m6502_get_registers reports it.
 * @return M6502_OK on success, M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS in the middle of an
 * instruction, an interrupt entry or reset, or when jammed, or another error code.
 * @note An interrupt that was already due at the last cycle stays due, whatever I is now.
 */
m6502_error_t m6502_set_registers(m6502_t* cpu, const m6502_registers_t* regs) {
    m6502_error_t error = m6502_validate_call(cpu, regs);

    if (error != M6502_OK) {
        return error;
    }
    if (cpu->step != STEP_OPCODE_FETCH || cpu->jammed || cpu->reset_pending) {
        return M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS;
    }

    cpu->regs = *regs;
    cpu->regs.p = m6502_normalized_status(regs->p);
    return M6502_OK;
}

/**
 * Get the current status register of the CPU.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to store the status register value.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_status(const m6502_t* cpu, uint8_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = m6502_normalized_status(cpu->regs.p);
    return M6502_OK;
}

/**
 * Get the current cycle count of the CPU.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to store the cycle count.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_cycle_count(const m6502_t* cpu, uint64_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->cycles;
    return M6502_OK;
}

/**
 * Check if the CPU is jammed.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to store the result (true if jammed, false otherwise).
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_is_jammed(const m6502_t* cpu, bool* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }

    *out = cpu->jammed;
    return M6502_OK;
}
