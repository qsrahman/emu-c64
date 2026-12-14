#ifndef C64_CPU_CPU6502_H
#define C64_CPU_CPU6502_H

#include <stdbool.h>
#include <stddef.h>

#include "c64_types.h"
#include "core/bus.h"

/* NMOS 6502, stepped one bus cycle at a time. It knows nothing but its bus: add port6510.h for
 * a 6510. See docs/cpu-6510.md. */

/* Status register bits. */
#define C64_FLAG_C 0x01u
#define C64_FLAG_Z 0x02u
#define C64_FLAG_I 0x04u
#define C64_FLAG_D 0x08u
#define C64_FLAG_B 0x10u /* exists only in the copy pushed on the stack */
#define C64_FLAG_U 0x20u /* unused; always reads as 1 */
#define C64_FLAG_V 0x40u
#define C64_FLAG_N 0x80u

typedef struct C64CpuState {
    C64Word pc;
    C64Byte a;
    C64Byte x;
    C64Byte y;
    C64Byte sp;
    C64Byte p; /* U set, B clear */
} C64CpuState;

typedef struct C64Cpu C64Cpu;

/* Copies *bus. The new CPU has a reset sequence pending. The caller owns the result; returns
 * NULL and fills *error on failure. */
C64Cpu* c64_cpu_create(const C64Bus* bus, C64Error* error);
void c64_cpu_destroy(C64Cpu* cpu); /* NULL is allowed. */

/* Abandons the current instruction and starts the 7-cycle reset sequence on the next tick.
 * A, X, Y and the other flags keep their values. */
void c64_cpu_reset(C64Cpu* cpu);

/* Runs exactly one clock cycle, which is exactly one bus access. */
void c64_cpu_tick(C64Cpu* cpu);

/* Ticks to the next instruction boundary and returns the cycles used. An interrupt or reset
 * sequence counts as one step. A jammed CPU runs a single cycle. */
unsigned c64_cpu_step(C64Cpu* cpu);

bool c64_cpu_at_boundary(const C64Cpu* cpu);
bool c64_cpu_is_jammed(const C64Cpu* cpu); /* executed a JAM opcode; only reset recovers */
C64Cycle c64_cpu_cycles(const C64Cpu* cpu);

/* Who is holding a line. Each source sets and releases only its own bit; the CPU combines them. */
typedef enum C64LineSource {
    C64_LINE_VIC = 0x01,
    C64_LINE_CIA1 = 0x02,
    C64_LINE_CIA2 = 0x04,
    C64_LINE_RESTORE = 0x08,
    C64_LINE_EXTERNAL = 0x10 /* cartridges and tests */
} C64LineSource;

/* Interrupt input lines. IRQ is level-sensitive; NMI is triggered when the first source asserts
 * it, so a second source cannot retrigger it while the first still holds it. */
void c64_cpu_set_irq(C64Cpu* cpu, C64LineSource source, bool asserted);
void c64_cpu_set_nmi(C64Cpu* cpu, C64LineSource source, bool asserted);

/* The RDY input. While any source holds it, the CPU repeats its next read cycle; write cycles
 * still happen. A held cycle makes no bus access. */
void c64_cpu_set_rdy_hold(C64Cpu* cpu, C64LineSource source, bool held);

void c64_cpu_get_state(const C64Cpu* cpu, C64CpuState* state);
/* Cycles of the current instruction or interrupt sequence already run; 0 between two. */
unsigned c64_cpu_instruction_cycle(const C64Cpu* cpu);
/* For tests and the debugger. Also abandons any instruction or interrupt in progress. */
void c64_cpu_set_state(C64Cpu* cpu, const C64CpuState* state);

/* One line describing the next instruction and the registers, e.g.
 * "0200  A9 42     LDA #$42     A:00 X:00 Y:00 SP:FD P:24 CYC:7". Reads memory with
 * C64_BUS_DEBUG, so it has no side effects. Meaningful at an instruction boundary. */
void c64_cpu_trace(const C64Cpu* cpu, char* out, size_t size);

#endif
