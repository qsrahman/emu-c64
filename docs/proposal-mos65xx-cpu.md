# Proposal: use mos65xx as the CPU, and follow its API

Status: **built on branch `mos65xx-cpu`, not merged** (2026-12-28; the decisions are in §6). A
standalone task outside the phases of `PLAN.md`. mos65xx is not changed by it. The switch is in the
commits `133a06e` (the copy) and `29612d7` (the port, with the new save-state versions). Remaining: the
switchable `peek` of decision 5, which comes with the disassembler listing work, and the removal of
`tests/m6502/` once mos65xx's CI runs the same data sets.

## 1. Problem

`Packages/M6502` is a CPU library written for this project. The author also keeps a separate
library, mos65xx (`../mos65xx`, MIT, v1.2.0 plus unreleased changes), that is the same kind of
library with a richer API: access kinds on every bus call, `quiet_held_reads`, run-until, opcode
metadata, the SO pin as a level, and its own test suite (Klaus Dormann, SingleStepTests, Tom Seddon,
a perfect6502 comparison). Keeping two CPU libraries means keeping two sets of CPU tests and fixes.

Wanted: emu-c64 uses mos65xx, and **emu-c64 changes to fit mos65xx's API**, not the other way
round. The CPU code in `Packages/M6502` goes away.

Success is observable:

1. The core and app test suites pass on the new CPU (§7).
2. A recorded run from a power-on to the BASIC prompt, and the soak test's lockstep run, give the
   same frames and states as before, except where §3 says they differ.
3. `Packages/M6502/Sources/M6502` holds mos65xx's sources at a recorded commit, and nothing else
   emulates a 6502.

## 2. Evidence: the two CPUs agree

A throwaway harness (not committed) built both libraries into one program, gave them the same random
64 KiB of RAM and random registers, and ticked them together with random pin changes. It compared
every cycle's bus access (address, direction, value) and the registers at each instruction boundary.
Random bytes include every undocumented opcode. mos65xx ran with `quiet_held_reads` (the old CPU's
held cycles make no bus access) and `unstable_magic` $EE.

| Pins driven | Cycles | Differences |
|---|---|---|
| none, IRQ and NMI | 40 M each | none |
| SO as emu-c64's drive uses it | 40 M each | none |
| RDY, with and without the others | 40 M each | a dozen trials, all at a JAM opcode (§3.3) |

mos65xx's own test suite (7 CTest targets) also passes in a scratch build. This shows the CPUs
agree on bus traffic. It does not show that emu-c64's suites pass on top of it: that is §7.

## 3. Behavior that changes, because emu-c64 complies

### 3.1 One magic value for ANE and LXA

ANE (`$8B`) and LXA (`$AB`) are two undocumented opcodes whose result depends on an analog constant
that differs between chips. An emulator picks a "magic" value; the results are `A = (A | magic) & X &
operand` for ANE and `A = X = (A | magic) & operand` for LXA.

Today the machine uses `$EF` for ANE, `$EE` when RDY held the cycle before the operand (both "as the
VICE project found it"), and `$EE` for LXA. mos65xx has one `unstable_magic`, `$EE` by default, for
both.

`$EF` and `$EE` differ only in bit 0, so the results differ only in bit 0 of A, and only when A's bit
0 is 0 while X's bit 0 and the operand's bit 0 are both 1. Decision 1 (§6) is whether to keep
`$EF` for ANE (which mos65xx cannot do) or take mos65xx's `$EE`.

### 3.2 Save states

The CPU section stores the old library's internal sequencing, which mos65xx does not share. The
`CPU ` and `DRVE` sections get a new version holding mos65xx's snapshot. There are **no save states
from before the switch** (decision 2), so nothing is converted and the old reader is removed: a state
whose CPU or drive section has an older version is refused as "a version this build does not read",
as `docs/save-states.md` already describes. New states are not readable by older builds.

### 3.3 JAM details

`m6502_is_jammed` is true from the JAM opcode's fetch cycle, one cycle earlier than today. With RDY
held at that moment the two disagree about when the instruction "ends". Bus traffic is identical.
The debugger's "jammed" label would appear one cycle sooner.

### 3.4 Calls that have no twin

| Old call | In mos65xx |
|---|---|
| `m6502_at_boundary` | The tick result (`INSTRUCTION_COMPLETE`, `INTERRUPT_COMPLETE`, `RESET_COMPLETE`), kept by the caller, or `m6502_get_trace(...).step == 0`. The old call stays true through held fetch cycles; the debugger needs that, so the machine keeps its own flag. |
| `m6502_instruction_cycle` | `m6502_get_trace(...).step` after a tick. |
| `m6502_set_state` anywhere | `m6502_set_registers`, only between instructions (returns `NOT_BETWEEN_INSTRUCTIONS`). The debugger already refuses edits mid-instruction; power-on and reset use `m6502_reset` and registers set at a boundary. |
| `m6502_disassemble(bytes, pc, …)` | `m6502_disassemble(cpu, address, …)`, which reads through the bus's `peek`. See §5. |
| `m6502_opcode_is_official`, `m6502_opcode_length` | `m6502_get_opcode_info`. |
| `m6502_create` / `m6502_destroy` | `m6502_init` on a struct the machine embeds; nothing to free. |
| `m6502_set_overflow` after the tick | `m6502_set_so_line(true)` **before** the tick of the cycle the pin fell in, `false` after it. The drive already decides `so_falls` before it ticks, so only the order of two lines in `drive1541.c` changes. The harness confirmed this ordering gives the same V flag. |

## 4. Design

### 4.1 Where the library lives

SwiftPM needs the sources inside the package, so `Packages/M6502/Sources/M6502` holds a **copy** of
mos65xx's `src/` and `include/` at a pinned commit, recorded in a one-line file next to them
(`Packages/M6502/MOS65XX_COMMIT`). A script `scripts/sync-mos65xx.sh <path-to-mos65xx>` copies it and
refuses a dirty tree. The target names stay (`m6502` for CMake, `M6502` for SwiftPM) so the rest of the
build files and `scripts/validate-build-configs.sh` are unchanged except for the source list. The
`cpp/` wrapper is not copied: `AGENTS.md` forbids C++ in the core.

mos65xx's license and copyright line go into `docs/third-party-notices.md` and the copied
`LICENSE`.

### 4.2 Call sites

All in `Packages/C64Core/Sources/C64Core`:

- `machine/machine.c`: the machine embeds an `m6502_t cpu` (and the drive an `m6502_t`), initialized
  with a bus whose `read` and `write` take the access kind and ignore it (the debugger can use it
  later) and `quiet_held_reads = true`. `report_cycle` reads the step from the trace. The tick keeps
  the three pin calls before it.
- `machine/debug.c`: the boundary flag, `instruction_cycle`, registers by `m6502_get_registers`, edits
  by `m6502_set_registers`, the disassembly (§5).
- `machine/state.c`: the CPU section written and read as `m6502_snapshot_t`, checked with
  `m6502_check_snapshot` before anything is applied; the readers for the old versions removed.
- `machine/memory_map.c`: one `get_state` becomes `get_registers`.
- `peripherals/drive1541.c`: creation, reset, the pin calls, and the SO order.

Every mos65xx function returns an error. The hot path (`m6502_tick`, the pin calls) can fail only if
the struct was corrupted from outside, so these calls are wrapped in one small macro that asserts in
debug builds, as mos65xx's own C++ wrapper does. Calls that can fail for ordinary reasons
(`set_registers`, `set_snapshot`) are checked and reported.

## 5. The disassembler

mos65xx's `m6502_disassemble` reads memory through the bus's `peek` and returns text up to
`M6502_DISASSEMBLY_SIZE`. emu-c64's `c64_machine_disassemble` reads bytes itself and so can
disassemble from the RAM view as well as the CPU's. The machine's `peek` becomes "the CPU view", and
`docs/proposal-disassembler.md` §3.1's RAM-only listing uses a second peek the debugger switches
(decision 5). The text format
(a `*` before undocumented mnemonics) is the same.

## 6. Decisions

1. **The single magic value: mos65xx's `$EE`** (decided). Its CPU is the more thoroughly tested one,
   and no test can say which constant is right, because real chips differ. Normal ANE therefore
   changes in the one case above (bit 0 of A); LXA and ANE after a held cycle do not change. §7
   adds a test that names that case.
2. **Old save states: none exist** (decided). No converter and no old reader; the new section
   version is the only one read.
3. **The CPU tests in emu-c64** (decided: port the wiring tests only). `tests/m6502` (1.9 k lines,
   testing the old library's API) and the CPU suites in `tests/external` (Klaus, SingleStepTests,
   Seddon) stop compiling with the old library. Ported to the new API: the tests of how the machine
   uses the CPU (`klaus_interrupt`, `play`, `tests/unit/test_port6510.c`). The pure CPU tests are
   removed only after mos65xx's CI runs the same data sets, so a test moves and does not vanish
   (`AGENTS.md` §7 forbids removing tests to get green).
4. **How the copy is kept** (decided: a sync script and a commit file, as §4.1 says).
5. **The disassembler's RAM view** (decided: a switchable `peek`). The debugger flips a switch so the
   machine's `peek` returns the CPU view or the RAM under it, and mos65xx formats the text. The
   RAM-only listing in `docs/proposal-disassembler.md` §3.1 keeps working.

## 7. Tests

- Before anything changes: a baseline on the old CPU, recorded in §7.1.
- After: the same commands, and the same hashes except for the differences in §3 (each named).
- New tests: a state saved at every cycle of a stretch loads and continues identically on the new
  CPU (`tests/unit/test_state.c` already does this); a state with the old CPU section version is
  refused; ANE with and without a held cycle, and LXA, give $EE-based results, with the old machine's normal ANE result shown beside it; the SO
  order gives the same V flag as the old call; the drive still loads a program.
- Xcode: the app's suite, and a launch that opens a program.

### 7.1 Baseline, old CPU

Taken 2026-12-28 on branch `mos65xx-cpu` at `e793de4`, Apple M4 Pro, macOS 27.3, with the author's own
ROMs, release build. Nothing was changed before it.

| Run | Result |
|---|---|
| `scripts/test-core.sh macos-release` (ROMs given by `C64_ROM_DIR`) | 18 of 18 passed, 71 s |
| `xcodebuild … test`, with `TEST_RUNNER_EMU_C64_TEST_ROMS` set | 189 tests, 0 failures, none skipped |
| `c64_soak ROMS --seconds 60 --seed 1` (PAL) | no differences |
| `c64_soak ROMS --ntsc --seconds 60 --seed 2` | no differences |
| `c64_soak ROMS --drive --seconds 60 --seed 3` | no differences |

Pictures and sound, to be compared after the port (`c64_frame ROMS …`; the program is the
KickAssembler template's `main.prg`, 57 bytes, which cycles the border and clicks the SID; it is
not in the repository: SHA-256 starts `a277ce22d7994b65`):

| Run | Picture hash | Sound (`--wav`, SHA-256 prefix, bytes) |
|---|---|---|
| PAL, BASIC, `--cycles 3000000` | `bfe9e6f58eac1cc9` | |
| NTSC, BASIC, `--cycles 3000000` | `eade0ecf2add61c9` | |
| PAL, `main.prg`, `--cycles 8000000` | `a643350addadaf26` | `bf21954f9fd29919`, 779,542 |
| NTSC, `main.prg`, `--cycles 8000000` | `d5efab1f367556f1` | `de5721ffe5b7c29e`, 750,976 |

The soak runs compare two machines with each other, so they show that the machine is deterministic,
not what it computes: the pictures and sound are what a change of CPU would show in. A state hash
across builds was not taken, since no tool prints one.

## 8. Order

One branch, because the two libraries share symbol names and cannot be linked together:

1. Copy mos65xx at the pinned commit; record it and the license.
2. Port the call sites and the state reader; ports of the CPU tests and of `tests/unit/test_port6510.c`.
3. New CPU and drive section versions, the readers for the old ones removed, and their tests.
4. Docs: `cpu-6510.md`, `architecture.md`, `c-api.md`, `onboarding-core.md`,
   `third-party-notices.md`, release notes.

Only the end of step 2 builds. The branch is merged when §7 passes.

## 9. Risks

- **The hidden dependency on `at_boundary`.** The debugger's behaviour in held cycles rests on it; the
  machine's own flag has to match it, which the debugger tests cover.
- **mos65xx is young.** Its changelog lists renamed public struct fields since 1.2.0. The pin and the copy protect
  emu-c64, and any fix goes to mos65xx first and is copied in.
- **Speed.** The harness saw 94 against 89 million cycles a second through the same wrappers. The real
  machine's per-cycle cost is dominated by the VIC-II and SID, so this is not expected to matter; it
  is measured after the port.
- **Fidelity to VICE.** Decision 1 gives up VICE's value for normal ANE ($EF) in exchange for one constant.
