#include "hardware/port6510.h"

#include <stdlib.h>

#include "core/error.h"

/* Bits 6 and 7 lead nowhere on the 6510, and nothing pulls bit 3, the datasette write line, either
 * way: as inputs they read what was last driven out of them, held by the pin's capacitance (which
 * on the chip fades after a while; that is not modeled). Bit 5, the datasette motor, reads 0 as
 * an input. */
#define FLOATING_BITS 0xC8u
#define MOTOR_BIT 0x20u

struct C64Port {
    C64Bus downstream;
    C64Byte direction;
    C64Byte data;
    C64Byte inputs;
    C64Byte held; /* the floating bits as last driven */
};

C64Port* c64_port_create(const C64Bus* downstream, C64Error* error) {
    C64Port* port;

    if (downstream == NULL || downstream->read == NULL || downstream->write == NULL) {
        (void)c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "invalid downstream bus");
        return NULL;
    }
    port = calloc(1, sizeof *port);
    if (port == NULL) {
        (void)c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate processor port");
        return NULL;
    }
    port->downstream = *downstream;
    port->inputs = 0xFF;
    return port;
}

void c64_port_destroy(C64Port* port) {
    free(port);
}

void c64_port_reset(C64Port* port) {
    port->direction = 0;
    port->data = 0;
}

void c64_port_set_inputs(C64Port* port, C64Byte levels) {
    port->inputs = levels;
}

C64Byte c64_port_pins(const C64Port* port) {
    const unsigned levels = (port->inputs & (0xFFu ^ (FLOATING_BITS | MOTOR_BIT))) | port->held;

    return (C64Byte)((port->data & port->direction) | (levels & (0xFFu ^ port->direction)));
}

static void drive_pins(C64Port* port) {
    const unsigned driven = port->direction & FLOATING_BITS;

    port->held = (C64Byte)((port->held & ~driven) | (port->data & driven));
}

C64Byte c64_port_read(const C64Port* port, C64Word address, C64BusSource source) {
    if (address < 2) {
        return address == 0 ? port->direction : c64_port_pins(port);
    }
    return port->downstream.read(port->downstream.context, address, source);
}

void c64_port_write(C64Port* port, C64Word address, C64Byte value, C64BusSource source) {
    if (address == 0) {
        port->direction = value;
        drive_pins(port);
    } else if (address == 1) {
        port->data = value;
        drive_pins(port);
    }
    /* The CPU's write to the port is a write cycle on the bus too, though the chip does not drive
     * the data lines: what that stores is for the bus to say. A debugger's write is no cycle. */
    if (address >= 2 || source == C64_BUS_CPU) {
        port->downstream.write(port->downstream.context, address, value, source);
    }
}

/* The signatures are fixed by m6502_bus_t, so context cannot be const. */
// cppcheck-suppress constParameterCallback
static uint8_t cpu_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)kind;
    return c64_port_read(context, address, C64_BUS_CPU);
}

static void cpu_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)kind;
    c64_port_write(context, address, value, C64_BUS_CPU);
}

// cppcheck-suppress constParameterCallback
static uint8_t cpu_peek(void* context, uint16_t address) {
    return c64_port_read(context, address, C64_BUS_DEBUG);
}

m6502_bus_t c64_port_bus(C64Port* port) {
    const m6502_bus_t bus = { .context = port, .read = cpu_read, .write = cpu_write, .peek = cpu_peek };
    return bus;
}

void c64_port_save_state(const C64Port* port, C64StateWriter* writer) {
    c64_state_put_u8(writer, port->direction);
    c64_state_put_u8(writer, port->data);
    c64_state_put_u8(writer, port->inputs);
    c64_state_put_u8(writer, port->held); /* added in version 2 */
}

void c64_port_load_state(C64Port* port, C64StateReader* reader, uint16_t version) {
    port->direction = c64_state_get_u8(reader);
    port->data = c64_state_get_u8(reader);
    port->inputs = c64_state_get_u8(reader);
    port->held = version > 1 ? (C64Byte)(c64_state_get_u8(reader) & FLOATING_BITS) : 0;
    drive_pins(port);
}
