/* Runs Klaus Dormann's interrupt test, built by build_interrupt_test.cmake. The test raises its
 * own interrupts by writing a feedback register at $BFFC: bit 0 drives IRQ and bit 1 NMI. It
 * signals the result by looping on one instruction, at $06F5 for success. */
#include <stdio.h>
#include <stdlib.h>

#include "cpu/cpu6502.h"

#define FEEDBACK 0xBFFCu
#define START 0x0400u
#define SUCCESS 0x06F5u
#define INSTRUCTION_LIMIT 1000000ul
/* A pending interrupt leaves a jump-to-self within a couple of steps. */
#define TRAP_REPEATS 16

typedef struct Machine {
    C64Byte memory[65536];
    C64Cpu* cpu;
} Machine;

static C64Byte bus_read(void* context, C64Word address, C64BusSource source) {
    const Machine* m = context;
    (void)source;
    return m->memory[address];
}

static void bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    Machine* m = context;
    (void)source;
    m->memory[address] = value;
    if (address == FEEDBACK) {
        c64_cpu_set_irq(m->cpu, C64_LINE_EXTERNAL, (value & 0x01u) != 0);
        c64_cpu_set_nmi(m->cpu, C64_LINE_EXTERNAL, (value & 0x02u) != 0);
    }
}

int main(int argc, char** argv) {
    static Machine machine;
    const C64Bus bus = { bus_read, bus_write, &machine };
    C64CpuState state = { .pc = START, .sp = 0xFF };
    C64Error error = { 0 };
    FILE* file;
    size_t length;
    C64Word previous = 0;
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
    machine.cpu = c64_cpu_create(&bus, &error);
    if (machine.cpu == NULL) {
        (void)fprintf(stderr, "%s\n", error.message);
        return EXIT_FAILURE;
    }
    (void)c64_cpu_step(machine.cpu); /* reset */
    c64_cpu_set_state(machine.cpu, &state);

    for (unsigned long i = 0; i < INSTRUCTION_LIMIT && repeats < TRAP_REPEATS; i++) {
        (void)c64_cpu_step(machine.cpu);
        c64_cpu_get_state(machine.cpu, &state);
        repeats = state.pc == previous ? repeats + 1 : 0;
        previous = state.pc;
    }
    status = repeats == TRAP_REPEATS && state.pc == SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
    (void)printf("%s at $%04X after %llu cycles\n", status == EXIT_SUCCESS ? "passed" : "FAILED",
                 (unsigned)state.pc, (unsigned long long)c64_cpu_cycles(machine.cpu));
    c64_cpu_destroy(machine.cpu);
    return status;
}
