# M6502

A cycle-stepped NMOS 6502 in ISO C17. It depends on nothing but the C standard library and has no
knowledge of any particular machine. Part of Emu C64 (MIT, see the repository's `LICENSE`), kept
separate so other emulators can use it. Behavior, timing rules and validation are in
[docs/cpu-6510.md](../../docs/cpu-6510.md).

## Use

```c
#include "m6502.h"

static uint8_t memory[65536];
static uint8_t bus_read(void* context, uint16_t address) { (void)context; return memory[address]; }
static void bus_write(void* context, uint16_t address, uint8_t value) { (void)context; memory[address] = value; }

const M6502Bus bus = { bus_read, bus_write, NULL /* optional peek, for m6502_trace */, NULL };
M6502* cpu = m6502_create(&bus);   /* a reset sequence is pending */
for (;;) {
    m6502_set_irq(cpu, irq_line);  /* pins are levels, sampled once per tick */
    m6502_tick(cpu);               /* exactly one bus access */
}
m6502_destroy(cpu);
```

- **Bus**: `read` and `write` are required; every call is one bus cycle. The context is borrowed.
- **Pins**: `m6502_set_irq` (level), `m6502_set_nmi` (edge on false to true) and `m6502_set_rdy_hold`
  (the CPU repeats its next read cycle, writes still happen). A system with several sources on one
  line ORs them itself. `m6502_reset` is the reset pin, and `m6502_set_overflow` is the SO pin: the
  system sees the falling edge and calls it right after that cycle's tick, and V is set unless an
  instruction writes V itself then.
- **Stepping**: `m6502_tick` is one cycle, `m6502_step` runs to the next instruction boundary.
  `m6502_get_state` and `m6502_instruction_cycle` let a host trace every cycle; there is no hook.
- **Opcodes**: `opcodes.h` has the table, instruction lengths and a disassembler.
- **Threading**: none; one owner per CPU.
- A 6510 (C64) is this CPU with an I/O port at `$0000`/`$0001` placed in front of its bus. That
  belongs to the system and is not part of this library.

Undocumented opcodes are implemented; ANE, LXA, SHA, SHX, SHY and TAS follow most chips, not all.
Decimal mode is NMOS. There is no 65C02 or 2A03 (no decimal mode) variant.

## Build

- CMake: `add_subdirectory(Packages/M6502)` and link the `m6502` target, or configure the directory
  on its own.
- SwiftPM: `.package(path: "Packages/M6502")` and the `M6502` product (the target is `M6502Core`).

The tests are in the repository's `tests/m6502` (Unity); `tests/external` has the Klaus Dormann and
SingleStepTests runners.
