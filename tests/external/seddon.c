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

static uint8_t bus_read(void* context, uint16_t address) {
    (void)context;
    return memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value) {
    (void)context;
    memory[address] = value;
}

int main(int argc, char** argv) {
    const M6502Bus bus = { bus_read, bus_write, NULL, NULL };
    M6502State state = { 0 };
    M6502* cpu;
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

    cpu = m6502_create(&bus);
    if (cpu == NULL) {
        (void)fprintf(stderr, "could not create the CPU\n");
        return EXIT_FAILURE;
    }
    (void)m6502_step(cpu); /* reset */
    while (!finished && m6502_cycles(cpu) < CYCLE_LIMIT) {
        m6502_get_state(cpu, &state);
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
        (void)m6502_step(cpu);
        if (m6502_is_jammed(cpu)) {
            break;
        }
    }

    const bool ok = finished && failed == 0 && passed > 0 && passed == begun;
    (void)printf("%s: %u tests, %u passed, %u failed, %s at $%04X after %llu cycles\n",
                 ok ? "passed" : "FAILED", begun, passed, failed, finished ? "finished" : "stopped",
                 (unsigned)state.pc, (unsigned long long)m6502_cycles(cpu));
    m6502_destroy(cpu);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
