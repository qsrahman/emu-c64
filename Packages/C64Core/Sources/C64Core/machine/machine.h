#ifndef C64_MACHINE_MACHINE_H
#define C64_MACHINE_MACHINE_H

#include "C64Core.h"

/* Internal access for tests and, later, the debugger: what the CPU would read or write at
 * address under the current banking. Peeking has no side effects. */
/* The last value written to $D7FF since reset, or -1. Test programs report their result there. */
int c64_machine_debug_exit(const C64Machine* machine);
C64Byte c64_machine_peek(const C64Machine* machine, C64Word address);
void c64_machine_poke(C64Machine* machine, C64Word address, C64Byte value);

#endif
