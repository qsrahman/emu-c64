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
    m6502_t cpu;
} Machine;

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)kind;
    const Machine* m = context;
    return m->memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)kind;
    Machine* m = context;
    m->memory[address] = value;
    if (address == FEEDBACK) {
        (void)m6502_set_irq_line(&m->cpu, (value & 0x01u) != 0);
        (void)m6502_set_nmi_line(&m->cpu, (value & 0x02u) != 0);
    }
}

int main(int argc, char** argv) {
    static Machine machine;
    const m6502_bus_t bus = { .context = &machine, .read = bus_read, .write = bus_write };
    m6502_registers_t state = { .pc = START, .sp = 0xFF };
    m6502_step_result_t step;
    uint64_t cycles;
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
    if (m6502_init(&machine.cpu, &bus, NULL) != M6502_OK || m6502_reset(&machine.cpu) != M6502_OK ||
        m6502_step_instruction(&machine.cpu, &step) != M6502_OK) { /* the reset */
        (void)fprintf(stderr, "could not start the CPU\n");
        return EXIT_FAILURE;
    }
    (void)m6502_set_registers(&machine.cpu, &state);

    for (unsigned long i = 0; i < INSTRUCTION_LIMIT && repeats < TRAP_REPEATS; i++) {
        (void)m6502_step_instruction(&machine.cpu, &step);
        (void)m6502_get_registers(&machine.cpu, &state);
        repeats = state.pc == previous ? repeats + 1 : 0;
        previous = state.pc;
    }
    status = repeats == TRAP_REPEATS && state.pc == SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
    (void)m6502_get_cycle_count(&machine.cpu, &cycles);
    (void)printf("%s at $%04X after %llu cycles\n", status == EXIT_SUCCESS ? "passed" : "FAILED",
                 (unsigned)state.pc, (unsigned long long)cycles);
    return status;
}
