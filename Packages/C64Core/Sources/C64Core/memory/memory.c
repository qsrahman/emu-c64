#include "memory/memory.h"

#include <stdlib.h>
#include <string.h>

#include "core/error.h"

struct C64Ram {
    C64Byte bytes[C64_RAM_SIZE];
};

C64Ram* c64_ram_create(C64Error* error) {
    C64Ram* ram = calloc(1, sizeof *ram);
    if (ram == NULL) {
        (void)c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate RAM");
    }
    return ram;
}

void c64_ram_destroy(C64Ram* ram) {
    free(ram);
}

C64Byte c64_ram_read(const C64Ram* ram, C64Word address) {
    return ram->bytes[address];
}

void c64_ram_write(C64Ram* ram, C64Word address, C64Byte value) {
    ram->bytes[address] = value;
}

C64Result c64_ram_load(C64Ram* ram, C64Word address, const C64Byte* data, size_t length,
                       C64Error* error) {
    if (data == NULL && length != 0) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no data to load");
    }
    if (length > C64_RAM_SIZE - address) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                             "load at $%04X would pass the end of memory", (unsigned)address);
    }
    if (length != 0) {
        memcpy(ram->bytes + address, data, length);
    }
    return C64_RESULT_OK;
}

/* The signature is fixed by C64Bus, so context cannot be const. */
// cppcheck-suppress constParameterCallback
static C64Byte bus_read(void* context, C64Word address, C64BusSource source) {
    (void)source;
    return c64_ram_read(context, address);
}

static void bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    (void)source;
    c64_ram_write(context, address, value);
}

C64Bus c64_ram_bus(C64Ram* ram) {
    const C64Bus bus = { bus_read, bus_write, ram };
    return bus;
}

void c64_ram_save_state(const C64Ram* ram, C64StateWriter* writer) {
    c64_state_put_bytes(writer, ram->bytes, sizeof ram->bytes);
}

void c64_ram_load_state(C64Ram* ram, C64StateReader* reader) {
    c64_state_get_bytes(reader, ram->bytes, sizeof ram->bytes);
}
