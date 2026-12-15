#include "hardware/port6510.h"

#include <stdlib.h>

#include "core/error.h"

struct C64Port {
    C64Bus downstream;
    C64Byte direction;
    C64Byte data;
    C64Byte inputs;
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
    return (C64Byte)((port->data & port->direction) | (port->inputs & ~port->direction));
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
    } else if (address == 1) {
        port->data = value;
    } else {
        port->downstream.write(port->downstream.context, address, value, source);
    }
}

/* The signatures are fixed by M6502Bus, so context cannot be const. */
// cppcheck-suppress constParameterCallback
static uint8_t cpu_read(void* context, uint16_t address) {
    return c64_port_read(context, address, C64_BUS_CPU);
}

static void cpu_write(void* context, uint16_t address, uint8_t value) {
    c64_port_write(context, address, value, C64_BUS_CPU);
}

// cppcheck-suppress constParameterCallback
static uint8_t cpu_peek(void* context, uint16_t address) {
    return c64_port_read(context, address, C64_BUS_DEBUG);
}

M6502Bus c64_port_bus(C64Port* port) {
    const M6502Bus bus = { cpu_read, cpu_write, cpu_peek, port };
    return bus;
}

void c64_port_save_state(const C64Port* port, C64StateWriter* writer) {
    c64_state_put_u8(writer, port->direction);
    c64_state_put_u8(writer, port->data);
    c64_state_put_u8(writer, port->inputs);
}

void c64_port_load_state(C64Port* port, C64StateReader* reader) {
    port->direction = c64_state_get_u8(reader);
    port->data = c64_state_get_u8(reader);
    port->inputs = c64_state_get_u8(reader);
}
