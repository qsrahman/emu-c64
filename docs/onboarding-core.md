# Onboarding: C64Core

C64Core is the emulator itself: a Commodore 64 written in ISO C17, with no platform code. It takes
ROM bytes, input and a cycle count, and produces video frames and audio samples. The macOS app is
one host; the test runners are another. For the app, see [onboarding-app.md](onboarding-app.md).

## Get it running

You need CMake 3.21 or later and Apple clang. No ROMs are needed for the main tests: they use
synthetic firmware.

```bash
cmake --preset macos-debug
```

```bash
cmake --build --preset macos-debug
```

```bash
ctest --preset macos-debug
```

`macos-asan` builds with AddressSanitizer and UBSan, `macos-tsan` with ThreadSanitizer, `macos-release` is for speed measurements and
long test runs. [development.md](development.md) covers formatting, static analysis and the tests
that need real ROMs or downloaded data.

## Rules that shape the code

These come from [AGENTS.md](../AGENTS.md) and [SPECS.md](../SPECS.md), and tests or checks enforce
several of them.

- Strict C17. No compiler extensions, bitfields or packed structs.
- No platform headers, files or environment variables. The caller passes bytes in.
- No allocation, I/O or logging in anything that runs every cycle.
- The machine has one owner thread. Only the frame exchange and audio ring are safe across threads.
- A hardware component includes only the public headers, `core/` and itself. Only `machine/` combines
  components. The `core_boundary` test fails otherwise.
- Hardware behavior belongs here, never in Swift.

## Layout

All paths are under `Packages/C64Core/Sources/C64Core/`.

| Directory | What is in it | Start with |
|---|---|---|
| `include/` | The public API | `C64Core.h` |
| `machine/` | Wiring and the cycle loop (`machine.c`), the memory map (`memory_map.c`), typing and PRG loading (`basic.c`), save states (`state.c`); `machine_internal.h` is shared by these four only | `machine.c` |
| `video/` | VIC-II and the frame exchange | `vicii.h` |
| `io/` | CIA 6526 (two of them), VIA 6522 (two in the 1541), and the keyboard matrix with the joysticks | `cia.h`, `via.h`, `keyboard.h` |
| `peripherals/` | The serial (IEC) bus, the 1541 drive computer, its disk and the GCR coding | `iec.h`, `drive1541.h`, `drivedisk.h`, `gcr.h` |
| `audio/` | SID and the sample ring | `sid.h` |
| `hardware/` | PLA address decoding; the 6510 port over the 6502 library | `pla.h`, `port6510.h` |
| `memory/` | 64 KiB of RAM | `memory.h` |
| `media/` | Media parsers (PRG, P00, D64, T64) | `d64.c` |
| `core/` | Bus interface, errors, version | `bus.h` |

The 6502 itself, with its opcode table and disassembler, is the separate library mos65xx, copied into
`Packages/M6502` (start with `Sources/M6502/include/m6502.h`; never edit the copy, run
`scripts/sync-mos65xx.sh`).

Each header opens with a comment saying what its module models and what it leaves out. Read those
before the `.c` files.

## How it fits together

```text
VIC-II ──▶ bank (CIA 2) ──▶ PLA view ──▶ RAM or character ROM, plus color RAM
   │ BA, IRQ
   ▼
CPU ──▶ 6510 port ──▶ PLA decode ──▶ RAM, BASIC, KERNAL, character ROM, or I/O
                                      I/O: VIC-II, SID, color RAM, CIA 1 and 2
```

The CPU knows only a `C64Bus`: a `read` and a `write` function with a context pointer. The 6510 port
wraps one bus in another to claim `$0000` and `$0001`. Below that, `memory_map.c` asks the PLA what is
at the address and reads RAM, a ROM or a chip.

The same separation applies elsewhere. The VIC-II reads through `C64VicMemory` callbacks and does
not know about banks. The PLA is a pure function of five input lines and does not know about the
processor port. The CIA does not know a keyboard exists: the machine computes what is on its pins.

## One cycle

This loop in `c64_machine_run_cycles` is the heart of the emulator. Read it before changing any
timing.

1. The VIC-II ticks. It fetches, draws eight pixels and may pull BA low.
2. Both CIAs tick.
3. Their interrupt lines, the VIC-II's, and BA (as RDY) are given to the CPU.
4. The CPU ticks: exactly one bus access, or none if RDY holds it on a read.
5. The cycle hook runs, if set.
6. Banking is updated from the processor port's pins.
7. The SID ticks, and sometimes produces a sample.
8. A finished frame is published.

The order is deliberate. Changing it moves interrupt and DMA timing and breaks test programs.

## The chips

**CPU.** A cycle-stepped state machine: `m6502_tick` performs one bus access, including the dummy
reads and writes of real hardware. Interrupt and reset sequences are modeled the same way. All
opcodes are implemented, the unstable ones with one fixed constant, and JAM stops the CPU. See [cpu-6510.md](cpu-6510.md).

**VIC-II.** A table built at init says what happens in each cycle of a raster line (63 for PAL, 65
for NTSC). Each tick follows the table: counters, bad lines, sprite DMA, then pixels. Color lookup
is delayed by one cycle, which is why `pending` exists. See [timing.md](timing.md).

**CIA.** The timers use shift registers (`count_pipe`, `load_pipe`) to reproduce the chip's internal
delays. Do not "simplify" them into plain counters.

**SID.** A digital approximation. The filter uses floating point, and samples are produced at the
host's rate.

**PLA.** A pure decode of LORAM, HIRAM, CHAREN, GAME and EXROM. Cartridge mappings are already
decoded, but no cartridge is connected yet.

**Paddles and the mouse.** The host sets them: `c64_machine_set_paddles` and
`c64_machine_move_mouse` store what the SID's POT lines should read for each control port
(`pot` and `mouse_counter` in `machine_internal.h`). The SID does not model the lines; `memory_map.c`
answers reads of `$D419` and `$D41A` itself, for the port that CIA 1's port A bits 7 and 6 select.
They are host input, like keys, so they are not in a saved state. Buttons are ordinary joystick lines.

**Open bus.** An address that nothing drives returns the VIC-II's last first-half fetch.

## The public API

`C64Core.h` is the only header a host includes. A minimal host does this:

1. `c64_machine_create` with a model (PAL or NTSC, SID revision).
2. `c64_machine_load_firmware` for BASIC, KERNAL and character ROM.
3. Optionally create a `C64FrameExchange` and a `C64Audio` and attach them.
4. `c64_machine_power_on`.
5. Loop: set keys and joysticks, `c64_machine_run_cycles`, read frames and samples.
6. Destroy the machine, then the exchange and ring it borrowed.

Failures return a `C64Result` and fill a caller-owned `C64Error`. Handles are opaque. The core copies
any bytes it keeps. The full list is in [c-api.md](c-api.md).

`machine/machine.h` adds `c64_machine_peek` and `c64_machine_poke` for tests. Peek has no side
effects. Poke goes through the processor port, so at `$D000` it may write a chip, not RAM.

## Save states

`machine/state.c` writes and reads the container; each component owns its fields:
`c64_<chip>_save_state(const T*, C64StateWriter*)` and `bool c64_<chip>_load_state(T* copy,
C64StateReader*)` in `cia.c`, `sid.c`, `vicii.c`, `port6510.c` and `memory.c`. The load functions
write into a *copy* of the live chip and range-check every field with the `c64_state_get_*_max`
readers; the machine commits all copies at once only after every section passed. The CPU state comes
from `m6502_get_snapshot` / `m6502_set_snapshot`, checked with `m6502_check_snapshot` before anything is applied. **When you add a field to a chip, add it to its
save and load functions**, and bump that section's version in `state.c` if the layout changes;
`tests/unit/test_state.c` fails if a field that matters is missed, because it compares a loaded
machine with one that kept running. Format and rules: [save-states.md](save-states.md).

## Making a change

**Add a source file.** Put it in a module directory; CMake and SwiftPM both pick up every `.c`. Run
`scripts/validate-build-configs.sh`. A new module must obey the include rule above.

**Change hardware behavior.** Write the failing test first, in the matching `tests/unit/test_*.c`,
and register it in that file's `run_*_tests`. Then fix, then check the VICE testbench for
regressions ([development.md](development.md#timing-test-programs)). A change that passes one
program often breaks another, so compare the whole result list.

**Add a public function.** Declare it in `C64Core.h` with a comment on ownership and threading,
implement it, add it to [c-api.md](c-api.md), and wrap it in the app's `Bridge/Machine.swift`.

**Add a media format.** Parse in `media/` from a byte buffer, checking every length before use. Let
`machine/` apply the result. `media/prg.c` is the pattern. Document it in
[media-formats.md](media-formats.md).

## Tests

| Test | What it checks | Needs |
|---|---|---|
| `c64_core_tests` | Unity unit tests, synthetic firmware | nothing |
| `core_boundary` | Include rules, ISO headers only | nothing |
| `frames_stress`, `audio_stress` | The two cross-thread buffers | nothing |
| `singlestep` | Every opcode's bus cycles | downloaded data |
| `klaus_functional`, `klaus_interrupt` | CPU test ROMs | downloaded data |
| `boot_basic` | Boots real firmware | your ROMs |
| `soak_short`, `c64_soak` | Two machines, same random input, states compared; long runs | your ROMs |
| VICE testbench | Whole-machine timing | ROMs and a checkout |

External tests are only registered when you point CMake at their data.

## Things that will surprise you

- RAM powers on in a repeating pattern of `$00` and `$FF`, as real chips roughly do. Software and
  tests can depend on it.
- Writes under ROM reach the RAM beneath.
- A read of some I/O registers changes state (collisions, CIA interrupt flags). Use peek in tools.
- A saved state includes the SID's output stage and the VIC-II's row being drawn, which only
  advance when an audio ring and a frame exchange are attached. Two machines are only comparable if
  both have them (the soak test does this).
- A write to `$D7FF` is recorded: the VICE test programs report their result there.
- There is no tape or cartridge yet. The 1541 is a computer of its own with a disk behind it, and
  it is in save states (`DRVE`). Its disk is byte-accurate, not bit-accurate: see
  [compatibility](compatibility.md).

## Do not copy from other emulators

This project is MIT licensed. VICE, VirtualC64 and reSID are GPL: you may study their behavior, but
copy no code.
