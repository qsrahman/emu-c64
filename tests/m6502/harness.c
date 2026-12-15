#include "harness.h"

#include <string.h>

#include "unity.h"

M6502* cpu;
BusAccess bus_log[64];
unsigned bus_log_count;
bool opcode_covered[256];

static uint8_t memory[65536];

static void record(uint16_t address, uint8_t value, bool write) {
    if (bus_log_count < sizeof bus_log / sizeof bus_log[0]) {
        bus_log[bus_log_count++] = (BusAccess){ address, value, write };
    }
}

static uint8_t bus_read(void* context, uint16_t address) {
    (void)context;
    record(address, memory[address], false);
    return memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value) {
    (void)context;
    memory[address] = value;
    record(address, value, true);
}

/* Unlogged: tracing must not look like bus traffic. */
static uint8_t bus_peek(void* context, uint16_t address) {
    (void)context;
    return memory[address];
}

void harness_start(void) {
    const M6502State initial = { .pc = PROGRAM, .sp = 0xFD, .p = M6502_FLAG_U };
    const M6502Bus bus = { bus_read, bus_write, bus_peek, NULL };

    harness_stop();
    memset(memory, 0, sizeof memory);
    cpu = m6502_create(&bus);
    TEST_ASSERT_NOT_NULL(cpu);
    (void)m6502_step(cpu); /* reset */
    set_regs(&initial);
}

void harness_stop(void) {
    m6502_destroy(cpu);
    cpu = NULL;
}

void poke(unsigned address, unsigned value) {
    memory[address & 0xFFFFu] = (uint8_t)value;
}

unsigned peek_ram(unsigned address) {
    return memory[address & 0xFFFFu];
}

void load_program(unsigned address, const uint8_t* bytes, unsigned length) {
    TEST_ASSERT_TRUE(address + length <= sizeof memory);
    memcpy(&memory[address], bytes, length);
}

M6502State regs(void) {
    M6502State state;
    m6502_get_state(cpu, &state);
    return state;
}

void set_regs(const M6502State* state) {
    m6502_set_state(cpu, state);
}

unsigned step(void) {
    bus_log_count = 0;
    return m6502_step(cpu);
}
