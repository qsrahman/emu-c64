/* Runs Klaus Dormann's 6502 functional test. It signals the result by looping on one
 * instruction: at $3469 for success (see bin_files/6502_functional_test.lst), elsewhere for
 * the failed check. Built with the suite's defaults, which include decimal mode. */
#include <stdio.h>
#include <stdlib.h>

#include "cpu/cpu6502.h"
#include "memory/memory.h"

#define START 0x0400u
#define SUCCESS 0x3469u
#define INSTRUCTION_LIMIT 100000000ul

int main(int argc, char** argv) {
    static C64Byte image[C64_RAM_SIZE];
    C64CpuState state = { .pc = START, .sp = 0xFF };
    C64Error error = { 0 };
    C64Ram* ram;
    C64Cpu* cpu;
    C64Bus bus;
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

    ram = c64_ram_create(&error);
    if (ram == NULL || c64_ram_load(ram, 0, image, length, &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "%s\n", error.message);
        c64_ram_destroy(ram);
        return EXIT_FAILURE;
    }
    bus = c64_ram_bus(ram);
    cpu = c64_cpu_create(&bus, &error);
    if (cpu == NULL) {
        (void)fprintf(stderr, "%s\n", error.message);
        c64_ram_destroy(ram);
        return EXIT_FAILURE;
    }
    (void)c64_cpu_step(cpu); /* reset */
    c64_cpu_set_state(cpu, &state);

    for (unsigned long i = 0; i < INSTRUCTION_LIMIT; i++) {
        const C64Word before = state.pc;
        (void)c64_cpu_step(cpu);
        c64_cpu_get_state(cpu, &state);
        if (state.pc == before) {
            status = state.pc == SUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
            break;
        }
    }
    (void)printf("%s at $%04X after %llu cycles\n", status == EXIT_SUCCESS ? "passed" : "FAILED",
                 (unsigned)state.pc, (unsigned long long)c64_cpu_cycles(cpu));

    c64_cpu_destroy(cpu);
    c64_ram_destroy(ram);
    return status;
}
