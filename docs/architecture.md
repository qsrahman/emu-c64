# Architecture

[SPECS.md](../SPECS.md) section 5 describes the target. This is what exists after Phase 6 and
the PRG, P00, D64 and T64 parts of Phase 7.

```text
EmuC64App ─ AppModel ─┬─ DataDirectory, ConfigurationStore, FirmwarePaths, FirmwareInspector
    │                 └─ EmulatorController ─ EmulatorWorker (thread) ─ Machine ──▶ C64Core (C17)
    ├─ InputController ◀─ EmulatorView (keys), VirtualKeyboardView, GameController
    ├─ MainWindowView ─ EmulatorDisplayContainer ─ MetalDisplayView ─ DisplayRenderer
    │                └─ FirmwareSetupView
    └─ SettingsView (machine, video, firmware, diagnostics)
```

- `AppModel` runs on the main actor. It reads firmware and configuration; the core never touches
  files.
- `EmulatorWorker` is the only owner of the machine. The UI queues typed commands and receives
  `MachineStatus` copies about ten times a second.
- The worker paces by the monotonic clock: every 4 ms it runs the cycles that have elapsed, carrying
  fractions forward. After a stall it makes up at most 100 ms and counts the rest as dropped.
- A machine exists only while powered. Each power on creates one from the firmware just read.
- Frames pass through a `C64FrameExchange`: the worker's machine publishes, the renderer takes the
  newest one, copies it into its own memory and releases it before drawing. Neither side waits. On a
  display that draws at under 100 Hz the renderer also takes frames between draws, every 4 ms, and
  keeps up to two in a `FrameQueue`, so a late or early frame does not cost one. The
  exchange outlives any machine, so powering off cannot leave the renderer with a dangling buffer.
- `DisplayRenderer` draws the chosen part of the frame with the machine's pixel aspect. It redraws at
  the display rate while the machine runs and only on changes otherwise.
- `EmulatorView` fits the window to the picture's shape, after a resize too, so no space is left
  beside the picture. Under it is `StatusBar`, of fixed height.
- `MainWindowView` reads `emulator.mode`, not `status`, so that the toolbar is not rebuilt while
  its Speed menu is open.
- Warp runs the machine without pacing, in chunks short enough to keep commands responsive.
- The speed setting (50%, 100% or 200%) scales the clock rate the pacing works to.
- `InputController` combines the Mac keyboard, the on-screen keyboard and controllers into one
  `InputState` and posts it to the worker on change. AppKit and GameController types stop there;
  the core sees C64 keys and joystick switches.
- Sound passes through a `C64Audio` ring: the worker's machine writes, the `AVAudioSourceNode`
  render block reads. The block only copies and converts, through memory allocated once. The ring
  outlives any machine. If the engine cannot start, emulation runs silently.

## Core

```text
VIC-II ──▶ bank (CIA 2) ──▶ PLA view ──▶ RAM or character ROM, plus color RAM
   │ BA, IRQ
   ▼
CPU ──▶ 6510 port ──▶ PLA decode ──▶ RAM, BASIC, KERNAL, character ROM, or I/O
                                      I/O: VIC-II, SID, color RAM, CIA 1 and 2
SID ── samples ─▶ C64Audio ring ─▶ host
CIA 1 ◀─ keyboard matrix, joysticks ── IRQ ─▶ CPU
CIA 2 ── VIC bank, serial lines ── NMI (with RESTORE) ─▶ CPU
CIA 2 ◀──▶ IEC bus (ATN, CLK, DATA) ◀──▶ 1541: VIA 1, its own 6502, RAM, ROM, VIA 2 (optional)
```

| Directory | Contents |
|---|---|
| `include/` | Public headers: `C64Core.h`, `c64_types.h` |
| `core/` | Bus interface, error helper, version, `state_io` (byte writer and reader with bounds and range checks, CRC-32) |
| `memory/` | RAM |
| `hardware/` | PLA address decoding; the 6510 processor port, on top of the 6502 library |
| `io/` | CIA 6526 and VIA 6522; the keyboard matrix and joystick lines |
| `peripherals/` | The serial (IEC) bus and the 1541 drive computer |
| `audio/` | SID and the sample ring |
| `video/` | VIC-II and frame exchange |
| `media/` | Media parsers (PRG, P00, D64, T64) |
| `machine/` | The machine: `machine.c` (lifecycle, cycle loop), `memory_map.c` (the system bus and the VIC-II's view), `basic.c` (typing, BASIC prompt, loading a PRG), `state.c` (save states, see [save-states.md](save-states.md)), `debug.c` (copies for the debugger, breakpoints, stepping, bus trace and overlay; see [debugger.md](debugger.md)) |

A component includes only the public headers, `core/` and itself; the `core_boundary` test enforces
this. The exceptions are `hardware/port6510`, which also includes `m6502.h`, and `peripherals/drive1541`, which also includes `m6502.h` and `io/via.h`: the drive is a whole computer. `machine/` is the one place the rest are combined. The PLA does not know about the processor port:
the machine copies the port's pins into the PLA's lines after every CPU tick.

## The 6502 library

The CPU is not part of `C64Core`. `Packages/M6502` is a copy of the separate library
[mos65xx](https://github.com/qsrahman/mos65xx) (CMake target `m6502`, SwiftPM product `M6502`), kept up to date by
`scripts/sync-mos65xx.sh` and never edited here. It depends on nothing but ISO C: its bus is a read
function, a write function and an optional side-effect-free peek, and its pins are plain levels. `C64Core` depends on it, never the
reverse; the `core_boundary` test checks both directions. The C64-specific parts stay in the core:

- `hardware/port6510` turns a `C64Bus` into the `m6502_bus_t` the CPU needs, adding the 6510's I/O port at
  `$0000` and `$0001`.
- The machine combines the IRQ and NMI sources (CIA 1 and the VIC-II, CIA 2 and RESTORE), drives RDY
  from the VIC-II's BA and reads the CPU's state for the cycle hook.

[Packages/M6502/README.md](../Packages/M6502/README.md) describes the library for reuse.

## The serial bus and the 1541

`peripherals/iec.h` is the bus: three open-collector lines (ATN, CLK, DATA), each low when any
participant pulls it, and every participant reads the result, its own pull included. The computer's
pull follows CIA 2's port A (bits 3, 4 and 5 through inverters) and is refreshed after every cycle;
the drive's follows its VIA 1. Nothing answers for the drive: a device is present only when
its own code pulls DATA.

`peripherals/drive1541` is the drive as a separate computer: a second `m6502_t` at 1 MHz with 2 KiB of
RAM, 16 KiB of the user's ROM and two VIAs (`io/via`). The machine runs it from the master clock with
an accumulator, so on PAL it gets one or two cycles of some master cycles and on NTSC none in some:
exactly 1,000,000 a second either way. The wiring (inverted inputs, the ATNA gate that pulls DATA
by itself while ATN and ATNA differ) is described at `c64_drive_tick`. The drive ROM is loaded like
the others but is optional, and a drive is attached only with `c64_machine_set_drive_attached`.

Behind VIA 2 is a disk, `peripherals/drivedisk`: a D64 image plus its 35 or 40 tracks as GCR bytes
(`peripherals/gcr`: sync, header, gap and data blocks as DOS reads them). `drive1541` turns the
disk at the speed of the track's density zone (26 to 32 drive cycles a byte), raises byte-ready
(CA1) and the SO pin when a byte passes the head, holds PB7 low during sync, and moves the head
when DOS drives the stepper phases on PB0 and PB1. The head starts on track 18, where DOS believes
it is at power on. A write (CB2 low) replaces bytes on the track under the head and marks it dirty;
`c64_machine_read_disk_image` decodes dirty tracks back onto the D64 image, and the host saves
that. All of this is in the core: Swift only moves bytes and shows the LED.

## Memory map

`hardware/pla.c` decodes LORAM, HIRAM, CHAREN, GAME and EXROM for all 32 combinations. Writes under
ROM reach the RAM beneath, except in Ultimax mode. The VIC-II's view (character ROM at `$1000` in
banks 0 and 2) feeds the chip. With no cartridge support,
GAME and EXROM stay high.

**Open bus:** an address nothing drives returns the VIC-II's last first-half fetch. Color RAM's upper
nibble reads the same way.
