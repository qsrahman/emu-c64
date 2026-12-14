#ifndef C64_CORE_BUS_H
#define C64_CORE_BUS_H

#include "c64_types.h"

/* Who is driving an access. Only the CPU does so far. */
typedef enum C64BusSource {
    C64_BUS_CPU,
    C64_BUS_VIC,
    C64_BUS_DEBUG /* inspection: implementations must have no side effects */
} C64BusSource;

/* The view of memory a bus master has. Every call is one access. Both functions are required
 * and cannot fail: an implementation decides what unmapped addresses return. The struct is
 * copied by its user; context is borrowed and must outlive that user. */
typedef struct C64Bus {
    C64Byte (*read)(void* context, C64Word address, C64BusSource source);
    void (*write)(void* context, C64Word address, C64Byte value, C64BusSource source);
    void* context;
} C64Bus;

#endif
