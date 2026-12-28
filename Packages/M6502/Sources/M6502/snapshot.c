/* Saving, checking and restoring the whole CPU state. */

#include "internal.h"

/**
 * Get a snapshot of the current CPU state.
 * @param cpu Pointer to the CPU state.
 * @param out Pointer to the structure to store the snapshot.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_snapshot(const m6502_t* cpu, m6502_snapshot_t* out) {
    m6502_error_t error = m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }
    *out = (m6502_snapshot_t){
        .regs = cpu->regs,
        .cycles = cpu->cycles,
        .work_addr = cpu->work_addr,
        .unindexed_addr = cpu->unindexed_addr,
        .opcode = cpu->opcode,
        .step = cpu->step,
        .carried_data = cpu->carried_data,
        .jammed = cpu->jammed,
        .index_fixed = cpu->index_fixed,
        .store_unmasked = cpu->store_unmasked,
        .rdy_held = cpu->rdy_held,
        .so_edge_pending = cpu->so_edge_pending,
        .so_edge_blocked = cpu->so_edge_blocked,
        .interrupt_entry = cpu->interrupt_entry,
        .irq_last_poll = cpu->irq_last_poll,
        .irq_prev_poll = cpu->irq_prev_poll,
        .nmi_last_poll = cpu->nmi_last_poll,
        .nmi_prev_poll = cpu->nmi_prev_poll,
        .reset_pending = cpu->reset_pending,
        .irq = cpu->irq,
        .nmi = cpu->nmi,
        .nmi_latched = cpu->nmi_latched,
        .rdy = cpu->rdy,
        .so = cpu->so,
    };
    return M6502_OK;
}

/**
 * Check if a snapshot represents a valid CPU state.
 *
 * What a CPU can be in: a step its sequence has (reset 0-6, a jam 1-5, otherwise below the
 * opcode's longest run), status with U set and B clear, and no jam while resetting. The rest are
 * free: addresses, data and the flags can be anything.
 *
 * @param snapshot Pointer to the snapshot to check.
 * @return M6502_OK if the snapshot is valid, or an error code on failure.
 */
m6502_error_t m6502_check_snapshot(const m6502_snapshot_t* snapshot) {
    const m6502_opcode_info_t* info;
    bool step_exists;

    if (snapshot == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    info = m6502_get_opcode_info(snapshot->opcode);
    if (snapshot->reset_pending) {
        step_exists = !snapshot->jammed && snapshot->step <= RESET_READ_VECTOR_HIGH;
    } else if (snapshot->jammed) {
        step_exists = info->op == M6502_OP_KIL && snapshot->step >= JAM_READ_NEXT &&
                      snapshot->step <= JAM_READ_FFFF_2;
    } else {
        step_exists = snapshot->step < info->max_cycles;
    }
    if (!step_exists || snapshot->regs.p != m6502_normalized_status(snapshot->regs.p) ||
        (snapshot->interrupt_entry && snapshot->opcode != OPCODE_BRK)) {
        return M6502_ERROR_INVALID_SNAPSHOT;
    }
    return M6502_OK;
}

/**
 * Set the CPU state from a snapshot.
 * @param cpu Pointer to the CPU state.
 * @param snapshot Pointer to the snapshot to apply.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_set_snapshot(m6502_t* cpu, const m6502_snapshot_t* snapshot) {
    m6502_error_t error = m6502_validate_call(cpu, snapshot);

    if (error != M6502_OK) {
        return error;
    }
    error = m6502_check_snapshot(snapshot);
    if (error != M6502_OK) {
        return error;
    }
    cpu->regs = snapshot->regs;
    cpu->cycles = snapshot->cycles;
    cpu->work_addr = snapshot->work_addr;
    cpu->unindexed_addr = snapshot->unindexed_addr;
    cpu->opcode = snapshot->opcode;
    cpu->step = snapshot->step;
    cpu->carried_data = snapshot->carried_data;
    cpu->jammed = snapshot->jammed;
    cpu->index_fixed = snapshot->index_fixed;
    cpu->store_unmasked = snapshot->store_unmasked;
    cpu->rdy_held = snapshot->rdy_held;
    cpu->so_edge_pending = snapshot->so_edge_pending;
    cpu->so_edge_blocked = snapshot->so_edge_blocked;
    cpu->interrupt_entry = snapshot->interrupt_entry;
    cpu->irq_last_poll = snapshot->irq_last_poll;
    cpu->irq_prev_poll = snapshot->irq_prev_poll;
    cpu->nmi_last_poll = snapshot->nmi_last_poll;
    cpu->nmi_prev_poll = snapshot->nmi_prev_poll;
    cpu->reset_pending = snapshot->reset_pending;
    cpu->irq = snapshot->irq;
    cpu->nmi = snapshot->nmi;
    cpu->nmi_latched = snapshot->nmi_latched;
    cpu->rdy = snapshot->rdy;
    cpu->so = snapshot->so;
    return M6502_OK;
}
