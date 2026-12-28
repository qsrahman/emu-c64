#ifndef M6502_H
#define M6502_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Marks the public functions. It is empty for a static library. Define M6502_SHARED when using the
 * library as a DLL or shared object (the CMake target does). M6502_BUILDING is for the library's
 * own sources.
 */
#if defined(M6502_SHARED) && defined(_WIN32)
#ifdef M6502_BUILDING
#define M6502_API __declspec(dllexport)
#else
#define M6502_API __declspec(dllimport)
#endif
#elif defined(M6502_SHARED) && defined(__GNUC__)
#define M6502_API __attribute__((visibility("default")))
#else
#define M6502_API
#endif

#define M6502_DEFAULT_UNSTABLE_MAGIC UINT8_C(0xEE)

/* API status. On error, output parameters remain unchanged and no tick is consumed. */
typedef enum {
    M6502_OK = 0,
    M6502_ERROR_NULL_ARGUMENT,
    M6502_ERROR_INVALID_BUS,
    M6502_ERROR_NOT_INITIALIZED,
    M6502_ERROR_INVALID_STATE,    // The CPU struct was changed from outside and cannot go on.
    M6502_ERROR_NO_PEEK,          // The operation needs the bus's peek callback.
    M6502_ERROR_BUFFER_TOO_SMALL, // The text does not fit in the caller's buffer.
    M6502_ERROR_INVALID_SNAPSHOT,  // The snapshot holds a state the CPU cannot be in.
    M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS  // The call is only allowed where an instruction ends.
} m6502_error_t;

typedef enum {
    M6502_ACCESS_OPCODE_FETCH,
    M6502_ACCESS_OPERAND_FETCH,
    M6502_ACCESS_DATA,
    M6502_ACCESS_DUMMY,
    M6502_ACCESS_STACK,
    M6502_ACCESS_VECTOR,
    M6502_ACCESS_JAM
} m6502_access_kind_t;

typedef uint8_t (*m6502_bus_read_fn)(void* context, uint16_t address, m6502_access_kind_t kind);
typedef void (*m6502_bus_write_fn)(void* context, uint16_t address, uint8_t value,
                                   m6502_access_kind_t kind);
typedef uint8_t (*m6502_bus_peek_fn)(void* context, uint16_t address);

/*
 * Callbacks are synchronous. read and write are required; peek is optional,
 * debugger-only, and must not trigger device side effects.
 */
typedef struct {
    void* context;
    m6502_bus_read_fn read;
    m6502_bus_write_fn write;
    m6502_bus_peek_fn peek;
} m6502_bus_t;

/*
 * A null config selects defaults; every unstable_magic byte value is valid. A zero-initialized
 * config has unstable_magic 0, quiet_held_reads false and decimal_disabled false.
 */
typedef struct {
    uint8_t unstable_magic;  // Chip-dependent constant mixed into XAA and LXA.
    /*
     * A read cycle RDY holds repeats on the real chip's pins, and by default the read callback is
     * called again for each held cycle. With this set it is not called at all: the cycle's info
     * still reports held, with data 0. Use it when something else owns the bus then, as the VIC-II
     * does in a C64, and a repeated read must not reach a device.
     */
    bool quiet_held_reads;
    /*
     * Makes ADC, SBC, RRA, ISC and ARR work in binary whatever D says, as on the Ricoh 2A03 of the
     * NES. D itself still sets, clears and is pushed as usual. Off by default: the NMOS 6502 has
     * decimal mode.
     */
    bool decimal_disabled;
} m6502_config_t;

/* Status snapshots keep U set and B clear. */
typedef struct {
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t sp;
    uint16_t pc;
    uint8_t p;
} m6502_registers_t;

typedef enum { M6502_BUS_READ, M6502_BUS_WRITE } m6502_bus_direction_t;

/* One tick's bus transaction; data is the value read or written. */
typedef struct {
    uint64_t cycle;              // The current CPU cycle number.
    uint16_t addr;               // The memory address accessed this cycle.
    uint8_t data;                // The value read from or written to the bus.
    m6502_bus_direction_t rw;    // The direction of the bus access.
    m6502_access_kind_t access;  // The kind of access performed.
    bool sync;                   // True on an opcode fetch, like the SYNC pin.
    bool held;  // RDY held this read cycle; access keeps the underlying read's kind.
} m6502_cycle_info_t;

/* A successful tick advances exactly one CPU cycle. */
typedef enum {
    M6502_TICK_PROGRESS,
    M6502_TICK_INSTRUCTION_COMPLETE,
    M6502_TICK_RESET_COMPLETE,
    M6502_TICK_JAMMED,
    M6502_TICK_INTERRUPT_COMPLETE  // The last cycle of an IRQ or NMI entry.
} m6502_tick_result_t;

/* Outcome returned by the instruction-stepping convenience wrapper. */
typedef enum {
    M6502_STEP_INSTRUCTION_COMPLETE,
    M6502_STEP_INTERRUPT_COMPLETE,
    M6502_STEP_JAMMED
} m6502_step_outcome_t;

/* cycles is the number of ticks consumed by m6502_step_instruction. */
typedef struct {
    uint64_t cycles;
    m6502_step_outcome_t outcome;
} m6502_step_result_t;

/* Every operation: documented first, then undocumented from M6502_OP_SLO on. */
typedef enum {
    M6502_OP_ADC,
    M6502_OP_AND,
    M6502_OP_ASL,
    M6502_OP_BCC,
    M6502_OP_BCS,
    M6502_OP_BEQ,
    M6502_OP_BIT,
    M6502_OP_BMI,
    M6502_OP_BNE,
    M6502_OP_BPL,
    M6502_OP_BRK,
    M6502_OP_BVC,
    M6502_OP_BVS,
    M6502_OP_CLC,
    M6502_OP_CLD,
    M6502_OP_CLI,
    M6502_OP_CLV,
    M6502_OP_CMP,
    M6502_OP_CPX,
    M6502_OP_CPY,
    M6502_OP_DEC,
    M6502_OP_DEX,
    M6502_OP_DEY,
    M6502_OP_EOR,
    M6502_OP_INC,
    M6502_OP_INX,
    M6502_OP_INY,
    M6502_OP_JMP,
    M6502_OP_JSR,
    M6502_OP_LDA,
    M6502_OP_LDX,
    M6502_OP_LDY,
    M6502_OP_LSR,
    M6502_OP_NOP,
    M6502_OP_ORA,
    M6502_OP_PHA,
    M6502_OP_PHP,
    M6502_OP_PLA,
    M6502_OP_PLP,
    M6502_OP_ROL,
    M6502_OP_ROR,
    M6502_OP_RTI,
    M6502_OP_RTS,
    M6502_OP_SBC,
    M6502_OP_SEC,
    M6502_OP_SED,
    M6502_OP_SEI,
    M6502_OP_STA,
    M6502_OP_STX,
    M6502_OP_STY,
    M6502_OP_TAX,
    M6502_OP_TAY,
    M6502_OP_TSX,
    M6502_OP_TXA,
    M6502_OP_TXS,
    M6502_OP_TYA,
    M6502_OP_SLO,
    M6502_OP_RLA,
    M6502_OP_SRE,
    M6502_OP_RRA,
    M6502_OP_SAX,
    M6502_OP_LAX,
    M6502_OP_DCP,
    M6502_OP_ISC,
    M6502_OP_ANC,
    M6502_OP_ALR,
    M6502_OP_ARR,
    M6502_OP_XAA,
    M6502_OP_AXS,
    M6502_OP_LXA,
    M6502_OP_USBC,
    M6502_OP_LAS,
    M6502_OP_AHX,
    M6502_OP_TAS,
    M6502_OP_SHX,
    M6502_OP_SHY,
    M6502_OP_KIL
} m6502_operation_t;

/* Every addressing mode; documented and undocumented opcodes share them. */
typedef enum {
    M6502_ADDRESSING_IMPLIED,
    M6502_ADDRESSING_ACCUMULATOR,
    M6502_ADDRESSING_IMMEDIATE,
    M6502_ADDRESSING_ZERO_PAGE,
    M6502_ADDRESSING_ZERO_PAGE_X,
    M6502_ADDRESSING_ZERO_PAGE_Y,
    M6502_ADDRESSING_ABSOLUTE,
    M6502_ADDRESSING_ABSOLUTE_X,
    M6502_ADDRESSING_ABSOLUTE_Y,
    M6502_ADDRESSING_RELATIVE,
    M6502_ADDRESSING_INDIRECT,
    M6502_ADDRESSING_INDEXED_INDIRECT,
    M6502_ADDRESSING_INDIRECT_INDEXED
} m6502_addressing_mode_t;

/*
 * JAM is op == M6502_OP_KIL; an unofficial NOP is op == M6502_OP_NOP with undocumented set. BRK has
 * length 1, though it also skips the byte after it. A JAM counts 1 cycle, its opcode fetch.
 */
typedef struct {
    uint8_t opcode;                // Opcode byte for the instruction.
    m6502_operation_t op;          // Operation performed by the instruction.
    m6502_addressing_mode_t mode;  // Addressing mode used by the instruction.
    uint8_t length;                // Instruction length in bytes.
    uint8_t min_cycles;            // Cycles with no page crossed and no branch taken.
    uint8_t max_cycles;            // Cycles at most, not counting those RDY holds.
    bool undocumented;             // True if the opcode is unofficial.
    bool unstable;                 // True if the opcode exhibits unstable behavior.
} m6502_opcode_info_t;

/* Caller-owned state; members are private and initialized by m6502_init. */
typedef struct {
    m6502_bus_t bus;
    m6502_config_t config;
    m6502_registers_t regs;
    uint64_t cycles;  // Total number of cycles executed.
    /* work_addr, unindexed_addr and carried_data carry values from one tick to the next.
     * These values are used internally to track the state of the current instruction across ticks.
     */
    uint16_t work_addr;       // Address for the current instruction.
    uint16_t unindexed_addr;  // Address before indexing, for the current instruction.
    uint8_t opcode;           // Opcode for the current instruction.
    uint8_t step;             // Step counter for the current instruction.
    uint8_t carried_data;     // Byte for the current instruction.
    bool initialized;   // True if the CPU has been initialized.
    bool jammed;        // True if the CPU is jammed.
    bool index_fixed;    // RDY held an unfixed indexed read, so its address is now the fixed one.
    bool store_unmasked; // RDY held the indexed read before a high-byte store: no mask on its value.
    bool rdy_held;        // RDY held the cycle just run.
    bool so_edge_pending; // The SO line became asserted and V is not yet set for it.
    bool so_edge_blocked; // ADC, SBC or CLV just wrote V, which can lose the next SO edge.
    bool interrupt_entry; // The BRK sequence in progress is an IRQ or NMI entry.
    bool irq_last_poll;  // IRQ was asserted and unmasked at the end of the last cycle,
    bool irq_prev_poll;  // and at the end of the one before: the next fetch acts on this.
    bool nmi_last_poll;  // The same two polls of nmi_latched.
    bool nmi_prev_poll;
    bool reset_pending;  // True if a reset is pending.
    bool irq;            // True if an IRQ is asserted.
    bool nmi;            // True if an NMI is asserted.
    bool nmi_latched;    // True if an NMI edge has arrived and not been taken.
    bool rdy;            // True if the CPU is ready.
    bool so;             // True if the SO line is asserted.
} m6502_t;

/* What one cycle did and where it left the CPU; a host can keep these and format them later. */
typedef struct {
    m6502_cycle_info_t cycle;
    m6502_registers_t regs;
    uint8_t opcode;  // Opcode of the instruction in progress or just finished.
    uint8_t step;    // Cycles of it completed; 0 when the next cycle fetches.
} m6502_trace_t;

/* Buffers of these sizes hold any disassembled instruction and any trace line. */
#define M6502_DISASSEMBLY_SIZE 24
#define M6502_TRACE_SIZE 128

/*
 * Everything the CPU is in the middle of, so that a host can save it at any cycle and restore it
 * later, in the same library version. The fields are the CPU's internal sequencing: save and
 * restore them whole, and do not assume what they mean or edit them. The bus, the config and the
 * memory are the host's, and are not in it; the input line levels are, so that an NMI edge that
 * has already been seen is not seen again.
 */
typedef struct {
    m6502_registers_t regs;
    uint64_t cycles;
    uint16_t work_addr;
    uint16_t unindexed_addr;
    uint8_t opcode;
    uint8_t step;
    uint8_t carried_data;
    bool jammed;
    bool index_fixed;
    bool store_unmasked;
    bool rdy_held;
    bool so_edge_pending;
    bool so_edge_blocked;
    bool interrupt_entry;
    bool irq_last_poll;
    bool irq_prev_poll;
    bool nmi_last_poll;
    bool nmi_prev_poll;
    bool reset_pending;
    bool irq;
    bool nmi;
    bool nmi_latched;
    bool rdy;
    bool so;
} m6502_snapshot_t;

/* bus, cpu are required; config may be null to select defaults. */
M6502_API m6502_error_t m6502_init(m6502_t* cpu, const m6502_bus_t* bus,
                                   const m6502_config_t* config);

/*
 * Schedule reset; this call performs no bus access. Call it between ticks, not from a bus
 * callback: the tick in progress would overwrite the sequence it sets up.
 */
M6502_API m6502_error_t m6502_reset(m6502_t* cpu);

/* cycle may be null; result is required. */
M6502_API m6502_error_t m6502_tick(m6502_t* cpu, m6502_cycle_info_t* cycle,
                                   m6502_tick_result_t* result);

/*
 * Ticks to the next instruction boundary. A pending reset ends the step when its sequence
 * completes, reported as M6502_STEP_INTERRUPT_COMPLETE. The fetch of a JAM reports
 * M6502_STEP_JAMMED, and so does a later call, which runs no cycle.
 * May wait indefinitely if RDY holds a read; use m6502_run for a cycle budget.
 */
M6502_API m6502_error_t m6502_step_instruction(m6502_t* cpu, m6502_step_result_t* result);

/* Runs exactly cycle_budget cycles on success; never overshoots the budget. */
M6502_API m6502_error_t m6502_run(m6502_t* cpu, uint64_t budget, uint64_t* cycles);

/*
 * Called after every cycle of m6502_run_until with the cycle's bus access and result. Return true
 * to end the run. It must not call back into the same CPU.
 */
typedef bool (*m6502_stop_fn)(void* context, const m6502_cycle_info_t* cycle,
                              m6502_tick_result_t result);

/*
 * Like m6502_run, but calls stop after each cycle and ends the run after the first one for which it
 * returns true, so a breakpoint or watchpoint is a test on the cycle: cycle->sync with cycle->addr
 * for an opcode fetch, or cycle->rw and cycle->addr for a bus access. *cycles is the number of
 * cycles run, including the stopping one, and *stopped says whether stop ended the run or the
 * budget did. A stop on the last cycle of the budget counts as stopped.
 */
M6502_API m6502_error_t m6502_run_until(m6502_t* cpu, uint64_t budget, m6502_stop_fn stop,
                                        void* context, uint64_t* cycles, bool* stopped);

/*
 * IRQ, NMI, and SO asserted values are active-high abstractions; RDY true means ready. Change them
 * between ticks. A call made from a bus callback is seen by the cycle in progress, so the line then
 * counts for that cycle rather than the next. NMI acts on the change to asserted, and one made
 * before the seventh cycle of a reset is dropped.
 */
M6502_API m6502_error_t m6502_set_irq_line(m6502_t* cpu, bool asserted);
M6502_API m6502_error_t m6502_set_nmi_line(m6502_t* cpu, bool asserted);
M6502_API m6502_error_t m6502_set_rdy_line(m6502_t* cpu, bool ready);
M6502_API m6502_error_t m6502_set_so_line(m6502_t* cpu, bool asserted);
M6502_API m6502_error_t m6502_get_registers(const m6502_t* cpu, m6502_registers_t* out);
/*
 * Sets the registers where an instruction has ended: the next cycle then fetches an opcode at the
 * new PC. In the middle of an instruction, of an interrupt entry or of reset, or when jammed, it
 * returns M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS and changes nothing. U and B are no register bits,
 * so P is stored as m6502_get_registers reports it. An interrupt that was already due at the last
 * cycle stays due, whatever I is set to now.
 */
M6502_API m6502_error_t m6502_set_registers(m6502_t* cpu, const m6502_registers_t* regs);
M6502_API m6502_error_t m6502_get_status(const m6502_t* cpu, uint8_t* out);
M6502_API m6502_error_t m6502_get_cycle_count(const m6502_t* cpu, uint64_t* out);
M6502_API m6502_error_t m6502_is_jammed(const m6502_t* cpu, bool* out);

/* Copies the CPU's whole state out, at an instruction boundary or in the middle of one. */
M6502_API m6502_error_t m6502_get_snapshot(const m6502_t* cpu, m6502_snapshot_t* out);
/*
 * Restores a snapshot, or returns M6502_ERROR_INVALID_SNAPSHOT and changes nothing if it holds a
 * state the CPU cannot be in (a step its instruction does not have, status bits that cannot be
 * set, a jam during reset). Whatever it accepts, the CPU then runs safely. The config and bus stay
 * as they were.
 */
M6502_API m6502_error_t m6502_set_snapshot(m6502_t* cpu, const m6502_snapshot_t* snapshot);
/* Whether m6502_set_snapshot would accept it, for checking before anything else is changed. */
M6502_API m6502_error_t m6502_check_snapshot(const m6502_snapshot_t* snapshot);

/*
 * Writes the instruction at address as text, such as "LDA ($10),Y", and its length in bytes.
 * Undocumented opcodes start with '*'. Reads only through peek, never read.
 */
M6502_API m6502_error_t m6502_disassemble(const m6502_t* cpu, uint16_t address, char* out,
                                          size_t size, uint8_t* length_out);

/* Call after m6502_tick with the cycle it reported. */
M6502_API m6502_error_t m6502_get_trace(const m6502_t* cpu, const m6502_cycle_info_t* cycle,
                                         m6502_trace_t* out);
M6502_API m6502_error_t m6502_format_trace(const m6502_trace_t* trace, char* out, size_t size);

/* Returns read-only metadata for every opcode byte. */
M6502_API const m6502_opcode_info_t* m6502_get_opcode_info(uint8_t opcode);

#ifdef __cplusplus
}
#endif

#endif
