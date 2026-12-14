#include "cpu/port6510.h"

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

/* The signature is fixed by C64Bus, so context cannot be const. */
// cppcheck-suppress constParameterCallback
static C64Byte bus_read(void* context, C64Word address, C64BusSource source) {
    const C64Port* port = context;

    if (address < 2) {
        return address == 0 ? port->direction : c64_port_pins(port);
    }
    return port->downstream.read(port->downstream.context, address, source);
}

static void bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    C64Port* port = context;

    if (address == 0) {
        port->direction = value;
    } else if (address == 1) {
        port->data = value;
    } else {
        port->downstream.write(port->downstream.context, address, value, source);
    }
}

C64Bus c64_port_bus(C64Port* port) {
    const C64Bus bus = { bus_read, bus_write, port };
    return bus;
}
