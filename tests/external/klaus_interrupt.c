/* Runs Klaus Dormann's interrupt test, built by build_interrupt_test.cmake. The test raises its
 * own interrupts by writing a feedback register at $BFFC: bit 0 drives IRQ and bit 1 NMI. It
 * signals the result by looping on one instruction, at $06F5 for success. */
#include <stdio.h>
#include <stdlib.h>

#include "m6502.h"

#define FEEDBACK 0xBFFCu
#define START 0x0400u
#define SUCCESS 0x06F5u
#define INSTRUCTION_LIMIT 1000000ul
/* A pending interrupt leaves a jump-to-self within a couple of steps. */
#define TRAP_REPEATS 16

typedef struct Machine {
    uint8_t memory[65536];
    M6502* cpu;
} Machine;

static uint8_t bus_read(void* context, uint16_t address) {
    const Machine* m = context;
    return m->memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value) {
    Machine* m = context;
    m->memory[address] = value;
    if (address == FEEDBACK) {
        m6502_set_irq(m->cpu, (value & 0x01u) != 0);
        m6502_set_nmi(m->cpu, (value & 0x02u) != 0);
    }
}

int main(int argc, char** argv) {
    static Machine machine;
    const M6502Bus bus = { bus_read, bus_write, NULL, &machine };
    M6502State state = { .pc = START, .sp = 0xFF };
    FILE* file;
    size_t length;
    uint16_t previous = 0;
    int repeats = 0;
    int status;

    if (argc != 2 || (file = fopen(argv[1], "rb")) == NULL) {
        (void)fprintf(stderr, "usage: c64_klaus_interrupt interrupt.bin\n");
        return EXIT_FAILURE;
    }
    length = fread(machine.memory, 1, sizeof machine.memory, file);
    (void)fclose(file);
    if (length != sizeof machine.memory) {
        (void)fprintf(stderr, "expected a 64 KiB image, got %zu bytes\n", length);
        return EXIT_FAILURE;
    }
    machine.cpu = m6502_create(&bus);
    if (machine.cpu == NULL) {
        (void)fprintf(stderr, "could not create the CPU\n");
        return EXIT_FAILURE;
    }
    (void)m6502_step(machine.cpu); /* reset */
    m6502_set_state(machine.cpu, &state);

    for (unsigned long i = 0; i < INSTRUCTION_LIMIT && repeats < TRAP_REPEATS; i++) {
        (void)m6502_step(machine.cpu);
        m6502_get_state(machine.cpu, &state);
        repeats = state.pc == previous ? repeats + 1 : 0;
        previous = state.pc;
    }
    status = repeats == TRAP_REPEATS && state.pc == SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
    (void)printf("%s at $%04X after %llu cycles\n", status == EXIT_SUCCESS ? "passed" : "FAILED",
                 (unsigned)state.pc, (unsigned long long)m6502_cycles(machine.cpu));
    m6502_destroy(machine.cpu);
    return status;
}
