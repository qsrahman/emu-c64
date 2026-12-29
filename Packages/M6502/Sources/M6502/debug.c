/* Text for people: the disassembler and the trace; none of it changes the CPU. */

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "internal.h"

/* ---- Diagnostics: disassembly and trace text ---- */

/**
 * Copy a finished line of text into the caller's buffer.
 *
 * Copies a finished line into the caller's buffer, or leaves the buffer alone if it is too small.
 *
 * @param text The text to copy.
 * @param out The output buffer.
 * @param size The size of the output buffer.
 * @return M6502_OK on success, or an error code if the buffer is too small.
 */
static m6502_error_t copy_text(const char* text, char* out, size_t size) {
    const size_t length = strlen(text);

    if (length >= size) {
        return M6502_ERROR_BUFFER_TOO_SMALL;
    }
    memcpy(out, text, length + 1);
    return M6502_OK;
}

/**
 * Disassemble a single instruction at the given address.
 * @param cpu Pointer to the CPU state.
 * @param address The address of the instruction to disassemble.
 * @param out Buffer to store the disassembled instruction text.
 * @param size Size of the output buffer.
 * @param length_out Pointer to store the length of the instruction in bytes.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_disassemble(const m6502_t* cpu, uint16_t address, char* out, size_t size,
                                uint8_t* length_out) {
    /* In the order of m6502_operation_t. */
    static const char names[][5] = {
        "ADC", "AND", "ASL", "BCC", "BCS", "BEQ",  "BIT", "BMI", "BNE", "BPL", "BRK", "BVC", "BVS",
        "CLC", "CLD", "CLI", "CLV", "CMP", "CPX",  "CPY", "DEC", "DEX", "DEY", "EOR", "INC", "INX",
        "INY", "JMP", "JSR", "LDA", "LDX", "LDY",  "LSR", "NOP", "ORA", "PHA", "PHP", "PLA", "PLP",
        "ROL", "ROR", "RTI", "RTS", "SBC", "SEC",  "SED", "SEI", "STA", "STX", "STY", "TAX", "TAY",
        "TSX", "TXA", "TXS", "TYA", "SLO", "RLA",  "SRE", "RRA", "SAX", "LAX", "DCP", "ISC", "ANC",
        "ALR", "ARR", "XAA", "AXS", "LXA", "USBC", "LAS", "AHX", "TAS", "SHX", "SHY", "KIL"
    };
    _Static_assert(sizeof names / sizeof names[0] == (size_t)M6502_OP_KIL + 1U,
                   "names must list every m6502_operation_t, in order");
    char operand[10] = "";
    char text[M6502_DISASSEMBLY_SIZE];
    const m6502_opcode_info_t* info;
    uint8_t low = 0;
    unsigned word = 0;
    m6502_error_t error;

    if (out == NULL || length_out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    error = m6502_validate_cpu(cpu);
    if (error != M6502_OK) {
        return error;
    }
    if (cpu->bus.peek == NULL) {
        return M6502_ERROR_NO_PEEK;
    }

    info = m6502_get_opcode_info(cpu->bus.peek(cpu->bus.context, address));
    if (info->length > 1) {
        low = cpu->bus.peek(cpu->bus.context, (uint16_t)(address + 1U));
        word = low;
    }
    if (info->length > 2) {
        word |= (unsigned)cpu->bus.peek(cpu->bus.context, (uint16_t)(address + 2U)) << 8;
    }

    switch (info->mode) {
        case M6502_ADDRESSING_IMPLIED:
            break;
        case M6502_ADDRESSING_ACCUMULATOR:
            (void)snprintf(operand, sizeof operand, " A");
            break;
        case M6502_ADDRESSING_IMMEDIATE:
            (void)snprintf(operand, sizeof operand, " #$%02X", word);
            break;
        case M6502_ADDRESSING_ZERO_PAGE:
            (void)snprintf(operand, sizeof operand, " $%02X", word);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_X:
            (void)snprintf(operand, sizeof operand, " $%02X,X", word);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_Y:
            (void)snprintf(operand, sizeof operand, " $%02X,Y", word);
            break;
        case M6502_ADDRESSING_ABSOLUTE:
            (void)snprintf(operand, sizeof operand, " $%04X", word);
            break;
        case M6502_ADDRESSING_ABSOLUTE_X:
            (void)snprintf(operand, sizeof operand, " $%04X,X", word);
            break;
        case M6502_ADDRESSING_ABSOLUTE_Y:
            (void)snprintf(operand, sizeof operand, " $%04X,Y", word);
            break;
        case M6502_ADDRESSING_RELATIVE:
            /* The target, not the offset: the offset counts from the next instruction. */
            word = (uint16_t)(address + 2U + low - (low >= 0x80U ? 0x100U : 0U));
            (void)snprintf(operand, sizeof operand, " $%04X", word);
            break;
        case M6502_ADDRESSING_INDIRECT:
            (void)snprintf(operand, sizeof operand, " ($%04X)", word);
            break;
        case M6502_ADDRESSING_INDEXED_INDIRECT:
            (void)snprintf(operand, sizeof operand, " ($%02X,X)", word & 0xFFU);
            break;
        case M6502_ADDRESSING_INDIRECT_INDEXED:
            (void)snprintf(operand, sizeof operand, " ($%02X),Y", word & 0xFFU);
            break;
    }

    (void)snprintf(text, sizeof text, "%s%s%s%s", info->undocumented ? "*" : "", names[info->op],
                   operand,
                   info->op == M6502_OP_KIL ? " ; JAM"
                   : info->unstable         ? " ; unstable"
                                            : "");
    error = copy_text(text, out, size);
    if (error == M6502_OK) {
        *length_out = info->length;
    }
    return error;
}

/**
 * Retrieve the current CPU trace information.
 * @param cpu Pointer to the CPU state.
 * @param cycle Pointer to the cycle information structure.
 * @param out Pointer to the trace structure to be filled.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_get_trace(const m6502_t* cpu, const m6502_cycle_info_t* cycle,
                              m6502_trace_t* out) {
    m6502_error_t error = cycle == NULL ? M6502_ERROR_NULL_ARGUMENT : m6502_validate_call(cpu, out);

    if (error != M6502_OK) {
        return error;
    }
    *out = (m6502_trace_t){
        .cycle = *cycle, .regs = cpu->regs, .opcode = cpu->opcode, .step = cpu->step
    };
    out->regs.p = m6502_normalized_status(out->regs.p);
    return M6502_OK;
}

/**
 * Format a CPU trace into a human-readable string.
 * @param trace Pointer to the trace information.
 * @param out Buffer to store the formatted string.
 * @param size Size of the output buffer.
 * @return M6502_OK on success, or an error code on failure.
 */
m6502_error_t m6502_format_trace(const m6502_trace_t* trace, char* out, size_t size) {
    static const char* const kinds[] = { "OPCODE", "OPERAND", "DATA", "DUMMY",
                                         "STACK",  "VECTOR",  "JAM" };
    const m6502_cycle_info_t* cycle;
    char text[M6502_TRACE_SIZE];

    if (trace == NULL || out == NULL) {
        return M6502_ERROR_NULL_ARGUMENT;
    }
    cycle = &trace->cycle;
    (void)snprintf(
        text, sizeof text,
        "%llu %c $%04X $%02X %-7s PC=%04X A=%02X X=%02X Y=%02X SP=%02X P=%02X OP=%02X STEP=%u%s%s",
        (unsigned long long)cycle->cycle, cycle->rw == M6502_BUS_WRITE ? 'W' : 'R',
        (unsigned)cycle->addr, (unsigned)cycle->data,
        (unsigned)cycle->access < sizeof kinds / sizeof kinds[0] ? kinds[cycle->access] : "?",
        (unsigned)trace->regs.pc, (unsigned)trace->regs.a, (unsigned)trace->regs.x,
        (unsigned)trace->regs.y, (unsigned)trace->regs.sp, (unsigned)trace->regs.p,
        (unsigned)trace->opcode, (unsigned)trace->step, cycle->sync ? " SYNC" : "",
        cycle->held ? " HELD" : "");
    return copy_text(text, out, size);
}
