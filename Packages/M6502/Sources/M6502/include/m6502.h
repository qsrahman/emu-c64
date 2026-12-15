#ifndef M6502_M6502_H
#define M6502_M6502_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* NMOS 6502, stepped one bus cycle at a time. It knows nothing but its bus and its pins, and
 * depends on nothing outside ISO C: the 6510's I/O port, wired-OR interrupt lines and everything
 * else a system adds belong to the system. See ../README.md.
 *
 * Threading: one M6502 is single-owner mutable state; no function may run concurrently with
 * another on the same CPU. */

/* The CPU's view of memory. Both functions are required and cannot fail: an implementation decides
 * what unmapped addresses return. Each read or write is one bus cycle. The struct is copied by
 * m6502_create; context is borrowed and must outlive the CPU.
 *
 * peek is optional. It returns what read would, with no side effects, and is used only by
 * m6502_trace; without it the trace shows registers alone. */
typedef struct M6502Bus {
    uint8_t (*read)(void* context, uint16_t address);
    void (*write)(void* context, uint16_t address, uint8_t value);
    uint8_t (*peek)(void* context, uint16_t address);
    void* context;
} M6502Bus;

/* Status register bits. */
#define M6502_FLAG_C 0x01u
#define M6502_FLAG_Z 0x02u
#define M6502_FLAG_I 0x04u
#define M6502_FLAG_D 0x08u
#define M6502_FLAG_B 0x10u /* exists only in the copy pushed on the stack */
#define M6502_FLAG_U 0x20u /* unused; always reads as 1 */
#define M6502_FLAG_V 0x40u
#define M6502_FLAG_N 0x80u

typedef struct M6502State {
    uint16_t pc;
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t sp;
    uint8_t p; /* U set, B clear */
} M6502State;

typedef struct M6502 M6502;

/* Copies *bus. The new CPU has a reset sequence pending. The caller owns the result; returns
 * NULL if the bus lacks read or write, or memory runs out. */
M6502* m6502_create(const M6502Bus* bus);
void m6502_destroy(M6502* cpu); /* NULL is allowed. */

/* Abandons the current instruction and starts the 7-cycle reset sequence on the next tick.
 * A, X, Y and the other flags keep their values. */
void m6502_reset(M6502* cpu);

/* Runs exactly one clock cycle, which is exactly one bus access. */
void m6502_tick(M6502* cpu);

/* Ticks to the next instruction boundary and returns the cycles used. An interrupt or reset
 * sequence counts as one step. A jammed CPU runs a single cycle. */
unsigned m6502_step(M6502* cpu);

bool m6502_at_boundary(const M6502* cpu);
bool m6502_is_jammed(const M6502* cpu); /* executed a JAM opcode; only reset recovers */
uint64_t m6502_cycles(const M6502* cpu);

/* The input pins, as levels (true is asserted, the pin low on the chip). They are sampled once per
 * m6502_tick. A system with several sources on one line combines them itself.
 * IRQ is level-sensitive. NMI is triggered by the line going from false to true. */
void m6502_set_irq(M6502* cpu, bool asserted);
void m6502_set_nmi(M6502* cpu, bool asserted);

/* The RDY input, held (low) when true. While held, the CPU repeats its next read cycle; write
 * cycles still happen. A held cycle makes no bus access. */
void m6502_set_rdy_hold(M6502* cpu, bool held);

void m6502_get_state(const M6502* cpu, M6502State* state);
/* Cycles of the current instruction or interrupt sequence already run; 0 between two. */
unsigned m6502_instruction_cycle(const M6502* cpu);
/* For tests and the debugger. Also abandons any instruction or interrupt in progress. */
void m6502_set_state(M6502* cpu, const M6502State* state);

/* One line describing the next instruction and the registers, e.g.
 * "0200  A9 42     LDA #$42     A:00 X:00 Y:00 SP:FD P:24 CYC:7". Reads memory with
 * the bus's peek, so it has no side effects. Meaningful at an instruction boundary. */
void m6502_trace(const M6502* cpu, char* out, size_t size);

#endif
