#ifndef M6502_TEST_HARNESS_H
#define M6502_TEST_HARNESS_H

#include <stdbool.h>
#include <stdint.h>

#include "m6502.h"

#define PROGRAM 0x0200u

/* The whole system under test: a CPU on a flat 64 KiB of RAM, nothing else. Every access reaching
 * the RAM is recorded. This file and the tests include only m6502 headers and Unity. */
typedef struct BusAccess {
    uint16_t address;
    uint8_t value;
    bool write;
} BusAccess;

extern M6502* cpu;
extern BusAccess bus_log[64];
extern unsigned bus_log_count;
/* Official opcodes some test has executed. */
extern bool opcode_covered[256];

/* Fresh zeroed RAM and a CPU past reset, with PC at PROGRAM, SP $FD and only U set. */
void harness_start(void);
void harness_stop(void);

void poke(unsigned address, unsigned value);
unsigned peek_ram(unsigned address);
void load_program(unsigned address, const uint8_t* bytes, unsigned length);
M6502State regs(void);
void set_regs(const M6502State* state);
/* Runs one step, clearing the bus log first, and returns the cycles used. */
unsigned step(void);

#endif
