#ifndef C64_MEMORY_MEMORY_H
#define C64_MEMORY_MEMORY_H

#include <stddef.h>

#include "c64_types.h"
#include "core/bus.h"

#define C64_RAM_SIZE 65536u

/* 64 KiB of RAM, zeroed on creation. No mirroring or banking: that is the PLA's job. */
typedef struct C64Ram C64Ram;

/* The caller owns the result. Returns NULL and fills *error on failure. */
C64Ram* c64_ram_create(C64Error* error);
void c64_ram_destroy(C64Ram* ram); /* NULL is allowed. */

C64Byte c64_ram_read(const C64Ram* ram, C64Word address);
void c64_ram_write(C64Ram* ram, C64Word address, C64Byte value);

/* Copies length bytes to address. Fails, writing nothing, if they would pass $FFFF. */
C64Result c64_ram_load(C64Ram* ram, C64Word address, const C64Byte* data, size_t length,
                       C64Error* error);

/* A bus that reads and writes this RAM. Valid while ram lives. */
C64Bus c64_ram_bus(C64Ram* ram);

#endif
