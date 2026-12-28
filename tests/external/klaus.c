/* Runs Klaus Dormann's 6502 functional test. It signals the result by looping on one
 * instruction: at $3469 for success (see bin_files/6502_functional_test.lst), elsewhere for
 * the failed check. Built with the suite's defaults, which include decimal mode. */
#include <stdio.h>
#include <stdlib.h>

#include "m6502.h"

#define START 0x0400u
#define SUCCESS 0x3469u
#define INSTRUCTION_LIMIT 100000000ul

static uint8_t image[65536];

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)kind;
    (void)context;
    return image[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)kind;
    (void)context;
    image[address] = value;
}

int main(int argc, char** argv) {
    m6502_registers_t state = { .pc = START, .sp = 0xFF };
    const m6502_bus_t bus = { .read = bus_read, .write = bus_write };
    m6502_t cpu;
    m6502_step_result_t step;
    uint64_t cycles;
    FILE* file;
    size_t length;
    int status = EXIT_FAILURE;

    if (argc != 2 || (file = fopen(argv[1], "rb")) == NULL) {
        (void)fprintf(stderr, "usage: c64_klaus 6502_functional_test.bin\n");
        return EXIT_FAILURE;
    }
    length = fread(image, 1, sizeof image, file);
    (void)fclose(file);
    if (length != sizeof image) {
        (void)fprintf(stderr, "expected a 64 KiB image, got %zu bytes\n", length);
        return EXIT_FAILURE;
    }

    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK ||
        m6502_step_instruction(&cpu, &step) != M6502_OK) { /* the reset */
        (void)fprintf(stderr, "could not start the CPU\n");
        return EXIT_FAILURE;
    }
    (void)m6502_set_registers(&cpu, &state);

    for (unsigned long i = 0; i < INSTRUCTION_LIMIT; i++) {
        const uint16_t before = state.pc;
        (void)m6502_step_instruction(&cpu, &step);
        (void)m6502_get_registers(&cpu, &state);
        if (state.pc == before) {
            status = state.pc == SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
            break;
        }
    }
    (void)m6502_get_cycle_count(&cpu, &cycles);
    (void)printf("%s at $%04X after %llu cycles\n", status == EXIT_SUCCESS ? "passed" : "FAILED",
                 (unsigned)state.pc, (unsigned long long)cycles);
    return status;
}
