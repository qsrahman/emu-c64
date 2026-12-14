#ifndef C64_TEST_CPU_HARNESS_H
#define C64_TEST_CPU_HARNESS_H

#include <stdbool.h>

#include "cpu/cpu6502.h"
#include "cpu/port6510.h"
#include "memory/memory.h"

#define PROGRAM 0x0200u

/* A CPU on 64 KiB of RAM that records every access reaching that RAM, optionally with the 6510
 * port in between. */
typedef enum HarnessCpu { PLAIN_6502, WITH_PORT } HarnessCpu;

typedef struct BusAccess {
    C64Word address;
    C64Byte value;
    bool write;
} BusAccess;

extern C64Ram* ram;
extern C64Cpu* cpu;
extern C64Port* port; /* NULL for PLAIN_6502 */
extern BusAccess bus_log[64];
extern unsigned bus_log_count;
/* Official opcodes some test has executed. */
extern bool opcode_covered[256];

/* Fresh zeroed RAM and a CPU past reset, with PC at PROGRAM, SP $FD and only U set. */
void harness_start(HarnessCpu kind);
void harness_stop(void);

void poke(unsigned address, unsigned value);
unsigned peek_ram(unsigned address);
void load_program(unsigned address, const C64Byte* bytes, unsigned length);
C64CpuState regs(void);
void set_regs(const C64CpuState* state);
/* Runs one step, clearing the bus log first, and returns the cycles used. */
unsigned step(void);

#endif
