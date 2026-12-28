/* Shared by the source files of the CPU. Not part of the API: only m6502.h is. */
#ifndef M6502_INTERNAL_H
#define M6502_INTERNAL_H

#include <m6502.h>

/*
 * The functions below are shared between files, so they carry the m6502_ prefix to stay clear
 * of the host program's own names in a static link. Everything else is static in its file.
 */

/* Bits of the status register. B exists only in copies pushed to the stack. */
#define P_C 0x01U
#define P_Z 0x02U
#define P_I 0x04U
#define P_D 0x08U
#define P_B 0x10U
#define P_U 0x20U
#define P_V 0x40U
#define P_N 0x80U

/* The opcodes whose behavior depends on their encoding rather than on their table row. */
#define OPCODE_BRK 0x00U
#define OPCODE_CLI 0x58U
#define OPCODE_SEI 0x78U

/*
 * The two steps that every instruction has. cpu->step counts the cycles of the instruction already
 * run: STEP_OPCODE_FETCH means none has, so the next cycle fetches an opcode, and an instruction
 * that finishes returns to it. STEP_AFTER_FETCH is the opcode just fetched, with the instruction's
 * own cycles still to come.
 */
enum {
    STEP_OPCODE_FETCH = 0,
    STEP_AFTER_FETCH = 1
};

/*
 * The cycles of BRK, and of the IRQ and NMI entries, which run the same sequence. cpu->step counts
 * the cycles of the instruction already run, and 0 means the next one is the opcode fetch, so each
 * name is the step at which the cycle it names runs. The opcode fetch itself is cycle 1.
 */
enum {
    BRK_DUMMY_READ = 1,       /* cycle 2: read the byte after BRK; BRK skips it, IRQ does not */
    BRK_PUSH_PCH = 2,         /* cycle 3 */
    BRK_PUSH_PCL = 3,         /* cycle 4 */
    BRK_PUSH_P = 4,           /* cycle 5: B is set in the pushed copy for BRK only */
    BRK_READ_VECTOR_LOW = 5,  /* cycle 6 */
    BRK_READ_VECTOR_HIGH = 6  /* cycle 7, the last */
};

/*
 * The cycles of RTS and RTI, by step. RTI pulls P, then PCL and PCH; RTS pulls PCL and PCH, then
 * steps past the byte at the address it returns to. As for BRK, a step is one less than the
 * cycle's number.
 */
enum {
    RETURN_DUMMY_READ = 1,       /* cycle 2: a read at PC, dropped */
    RETURN_STACK_DUMMY_READ = 2, /* cycle 3: a read of the stack at SP, dropped */
    RETURN_PULL_FIRST = 3,       /* cycle 4: RTI pulls P; RTS pulls PCL */
    RETURN_PULL_SECOND = 4,      /* cycle 5: RTI pulls PCL; RTS pulls PCH */
    RETURN_LAST = 5              /* cycle 6: RTI pulls PCH; RTS reads at PC and steps past it */
};

/*
 * The cycles of reset, by the step at which each runs. Reset has no opcode fetch: its first cycle
 * is step 0, so a step is one less than the cycle's number, as for BRK, and there are seven.
 */
enum {
    RESET_READ_PC_1 = 0,       /* cycle 1: a dummy read of PC; I is set */
    RESET_READ_PC_2 = 1,       /* cycle 2: the same again */
    RESET_READ_STACK_1 = 2,    /* cycles 3 to 5: reads where an interrupt would push; SP drops */
    RESET_READ_STACK_2 = 3,
    RESET_READ_STACK_3 = 4,
    RESET_READ_VECTOR_LOW = 5, /* cycle 6 */
    RESET_READ_VECTOR_HIGH = 6 /* cycle 7, the last */
};

/*
 * The cycles of a jammed CPU, by step. A KIL's fetch leaves step at 1, and each cycle read after
 * that moves it on until JAM_READ_FFFF_2, which repeats.
 */
enum {
    JAM_READ_NEXT = 1,    /* the byte after the opcode */
    JAM_READ_FFFF_1 = 2,  /* $FFFF */
    JAM_READ_FFFE_1 = 3,  /* $FFFE, twice */
    JAM_READ_FFFE_2 = 4,
    JAM_READ_FFFF_2 = 5   /* $FFFF, and again every cycle until reset */
};

/* The vectors: where the low byte of a handler's address is, and the high byte follows. */
#define VECTOR_NMI UINT16_C(0xFFFA)
#define VECTOR_RESET UINT16_C(0xFFFC)
#define VECTOR_IRQ UINT16_C(0xFFFE)

/* The operation of the instruction in progress. */
static inline m6502_operation_t current_op(const m6502_t* cpu) {
    return m6502_get_opcode_info(cpu->opcode)->op;
}

/* What an opcode does at its last cycle: a read, a plain store, or a read-modify-write. */
typedef enum { OPERATION_READ, OPERATION_WRITE, OPERATION_MODIFY } operation_class_t;

/* Defined in m6502.c: argument checks and the bus access every cycle makes. */
m6502_error_t m6502_validate_cpu(const m6502_t* cpu);
m6502_error_t m6502_validate_call(const m6502_t* cpu, const void* out);
uint8_t m6502_normalized_status(uint8_t status);
bool m6502_read_cycle(m6502_t* cpu, uint16_t addr, m6502_access_kind_t access,
                      m6502_cycle_info_t* cycle_out, uint8_t* data);
void m6502_write_cycle(m6502_t* cpu, uint16_t addr, uint8_t data, m6502_access_kind_t access,
                       m6502_cycle_info_t* cycle_out);

/* Defined in execute.c: the effect of an operation on registers and flags. */
void m6502_set_nz(m6502_t* cpu, uint8_t value);
void m6502_execute_read(m6502_t* cpu, uint8_t value);
uint8_t m6502_store_value(const m6502_t* cpu);
uint8_t m6502_execute_modify(m6502_t* cpu, uint8_t value);
operation_class_t m6502_operation_class(uint8_t opcode);
void m6502_execute_implied(m6502_t* cpu);

/* Defined in addressing.c: the cycles of each addressing mode. */
bool m6502_fetch_operand(m6502_t* cpu, m6502_cycle_info_t* cycle_out, uint8_t* value);
m6502_tick_result_t m6502_tick_immediate(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_zeropage(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_zeropage_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_absolute(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_absolute_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_indexed_indirect(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_indirect_indexed(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_implied(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_branch(m6502_t* cpu, m6502_cycle_info_t* cycle_out);

/* Defined in control.c: the cycles of the stack and flow-control instructions. */
m6502_tick_result_t m6502_tick_push(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_pull(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_jump(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_jsr(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_return(m6502_t* cpu, m6502_cycle_info_t* cycle_out);
m6502_tick_result_t m6502_tick_brk(m6502_t* cpu, m6502_cycle_info_t* cycle_out);

#endif
