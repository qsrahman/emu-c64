#ifndef C64_CPU_PORT6510_H
#define C64_CPU_PORT6510_H

#include "c64_types.h"
#include "core/bus.h"
#include "core/state_io.h"
#include "m6502.h"

/* The 6510's on-chip I/O port, as a layer between a CPU and the rest of the bus: $0000 (data
 * direction, 1 is output) and $0001 (data) are answered here, so their reads never reach the
 * downstream bus. A CPU write to them does, as on the chip, where the data lines are then not
 * driven: the bus decides what gets stored. Every other access passes through. An m6502_t with this
 * in front of its bus is a 6510. */
typedef struct C64Port C64Port;

/* Copies *downstream. All pins start as inputs, with external levels $FF. The caller owns the
 * result; returns NULL and fills *error on failure. */
C64Port* c64_port_create(const C64Bus* downstream, C64Error* error);
void c64_port_destroy(C64Port* port); /* NULL is allowed. */

/* Makes every pin an input. Reset is one pin on the chip: reset the CPU and the port together. */
void c64_port_reset(C64Port* port);

/* One access through the port, for anyone who needs the C64 bus view with a source. */
C64Byte c64_port_read(const C64Port* port, C64Word address, C64BusSource source);
void c64_port_write(C64Port* port, C64Word address, C64Byte value, C64BusSource source);

/* The bus to give the CPU: its reads and writes are C64_BUS_CPU accesses, its peek a C64_BUS_DEBUG
 * read. Valid while port lives. */
m6502_bus_t c64_port_bus(C64Port* port);

/* The version c64_port_save_state writes; the load takes this or an older one. */
#define C64_PORT_STATE_VERSION 2

/* Save states: the direction register, the data latch, the external levels and, from version 2,
 * the held levels of the unconnected pins. The load cannot fail once the reader holds that many
 * bytes. */
void c64_port_save_state(const C64Port* port, C64StateWriter* writer);
void c64_port_load_state(C64Port* port, C64StateReader* reader, uint16_t version);

/* Levels driven onto the pins from outside. Pins configured as outputs ignore them. */
void c64_port_set_inputs(C64Port* port, C64Byte levels);
/* Level of each pin: the data latch on outputs, the external level on inputs. This is what the
 * PLA will read, and what a read of $0001 returns. */
C64Byte c64_port_pins(const C64Port* port);

#endif
