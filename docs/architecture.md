# Architecture

[SPECS.md](../SPECS.md) section 5 describes the target. This is what exists after Phase 1.

```text
EmuC64App ─ AppModel ─ EmulatorController ─ CoreInfo ──▶ C64Core (C17)
    │           └─ DataDirectory, ConfigurationStore, FirmwarePaths
    └─ MainWindowView ─ EmulatorDisplayContainer ─ MetalDisplayView ─ DisplayRenderer
```

- `AppModel` prepares the data directory and configuration once, on the main actor. Problems are
  shown in the window and logged; the app still opens.
- `EmulatorController` is a placeholder. It owns no machine and no worker thread.
- `DisplayRenderer` clears the view. It draws only when the view is invalidated.

## Core

```text
CPU ──C64Bus──▶ 6510 port ──C64Bus──▶ RAM   (Phase 2: PLA ▶ RAM, ROM, I/O)
```

| Directory | Contents |
|---|---|
| `include/` | Public headers: `C64Core.h`, `c64_types.h` |
| `core/` | Bus interface, error helper, version |
| `cpu/` | 6502 CPU, 6510 processor port, opcode table and disassembler |
| `memory/` | RAM |

A component includes only the public headers, `core/` and itself, and talks to the rest of the
machine through `C64Bus` and its own signal functions; the `core_boundary` test enforces this.
Wiring them together is the machine's job (Phase 2). The app does not reach the CPU yet: the public
API is described in [c-api.md](c-api.md).
