#include "cpu_harness.h"

#include "unity.h"

C64Ram* ram;
C64Cpu* cpu;
C64Port* port;
BusAccess bus_log[64];
unsigned bus_log_count;
bool opcode_covered[256];

static void record(C64Word address, C64Byte value, bool write) {
    if (bus_log_count < sizeof bus_log / sizeof bus_log[0]) {
        bus_log[bus_log_count++] = (BusAccess){ address, value, write };
    }
}

static C64Byte read_logged(void* context, C64Word address, C64BusSource source) {
    const C64Byte value = c64_ram_read(context, address);
    if (source == C64_BUS_CPU) {
        record(address, value, false);
    }
    return value;
}

static void write_logged(void* context, C64Word address, C64Byte value, C64BusSource source) {
    (void)source;
    c64_ram_write(context, address, value);
    record(address, value, true);
}

void harness_start(HarnessCpu kind) {
    const C64CpuState initial = { .pc = PROGRAM, .sp = 0xFD, .p = C64_FLAG_U };
    C64Bus bus = { read_logged, write_logged, NULL };
    C64Error error = { 0 };

    harness_stop();
    ram = c64_ram_create(&error);
    TEST_ASSERT_NOT_NULL(ram);
    bus.context = ram;
    if (kind == WITH_PORT) {
        port = c64_port_create(&bus, &error);
        TEST_ASSERT_NOT_NULL(port);
        bus = c64_port_bus(port);
    }
    cpu = c64_cpu_create(&bus, &error);
    TEST_ASSERT_NOT_NULL(cpu);
    (void)c64_cpu_step(cpu); /* reset */
    set_regs(&initial);
}

void harness_stop(void) {
    c64_cpu_destroy(cpu);
    c64_port_destroy(port);
    c64_ram_destroy(ram);
    cpu = NULL;
    port = NULL;
    ram = NULL;
}

void poke(unsigned address, unsigned value) {
    c64_ram_write(ram, (C64Word)address, (C64Byte)value);
}

unsigned peek_ram(unsigned address) {
    return c64_ram_read(ram, (C64Word)address);
}

void load_program(unsigned address, const C64Byte* bytes, unsigned length) {
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_ram_load(ram, (C64Word)address, bytes, length, NULL));
}

C64CpuState regs(void) {
    C64CpuState state;
    c64_cpu_get_state(cpu, &state);
    return state;
}

void set_regs(const C64CpuState* state) {
    c64_cpu_set_state(cpu, state);
}

unsigned step(void) {
    bus_log_count = 0;
    return c64_cpu_step(cpu);
}
