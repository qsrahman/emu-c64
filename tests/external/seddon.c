/* Runs the generic build of Tom Seddon's 6502 tests (https://github.com/tom-seddon/6502-tests):
 * decimal arithmetic and the stable undocumented opcodes. The image loads at $2000 and leaves
 * eight-byte hooks near its start for the host; one instruction fetched at a hook is one event.
 *
 * usage: c64_seddon IMAGE */
#include <stdio.h>
#include <stdlib.h>

#include "m6502.h"

#define LOAD_ADDRESS 0x2000u
#define TEST_BEGIN 0x200Bu /* returns with C set, so the test runs */
#define TEST_FAIL 0x2013u
#define TEST_PASS 0x201Bu
#define FINISH 0x202Bu
#define PRINT_CHAR 0x2033u /* the character is in A */
#define CYCLE_LIMIT 2000000000ull

static uint8_t memory[65536];

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)kind;
    (void)context;
    return memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)kind;
    (void)context;
    memory[address] = value;
}

int main(int argc, char** argv) {
    const m6502_bus_t bus = { .read = bus_read, .write = bus_write };
    m6502_registers_t state = { 0 };
    m6502_t cpu;
    m6502_step_result_t step;
    uint64_t cycles = 0;
    bool jammed = false;
    FILE* file;
    size_t length;
    unsigned begun = 0;
    unsigned passed = 0;
    unsigned failed = 0;
    bool finished = false;

    if (argc != 2 || (file = fopen(argv[1], "rb")) == NULL) {
        (void)fprintf(stderr, "usage: c64_seddon IMAGE\n");
        return EXIT_FAILURE;
    }
    length = fread(&memory[LOAD_ADDRESS], 1, sizeof memory - LOAD_ADDRESS, file);
    (void)fclose(file);
    if (length == 0) {
        (void)fprintf(stderr, "%s: empty\n", argv[1]);
        return EXIT_FAILURE;
    }
    memory[0xFFFC] = LOAD_ADDRESS & 0xFFu; /* reset goes straight to the image */
    memory[0xFFFD] = LOAD_ADDRESS >> 8;

    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK ||
        m6502_step_instruction(&cpu, &step) != M6502_OK) { /* the reset */
        (void)fprintf(stderr, "could not start the CPU\n");
        return EXIT_FAILURE;
    }
    while (!finished && cycles < CYCLE_LIMIT) {
        (void)m6502_get_registers(&cpu, &state);
        switch (state.pc) {
            case TEST_BEGIN:
                ++begun;
                break;
            case TEST_FAIL:
                ++failed;
                break;
            case TEST_PASS:
                ++passed;
                break;
            case FINISH:
                finished = true;
                break;
            case PRINT_CHAR:
                if (state.a != '\r') {
                    (void)putchar(state.a);
                }
                break;
            default:
                break;
        }
        (void)m6502_step_instruction(&cpu, &step);
        (void)m6502_get_cycle_count(&cpu, &cycles);
        (void)m6502_is_jammed(&cpu, &jammed);
        if (jammed) {
            break;
        }
    }

    const bool ok = finished && failed == 0 && passed > 0 && passed == begun;
    (void)printf("%s: %u tests, %u passed, %u failed, %s at $%04X after %llu cycles\n",
                 ok ? "passed" : "FAILED", begun, passed, failed, finished ? "finished" : "stopped",
                 (unsigned)state.pc, (unsigned long long)cycles);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
