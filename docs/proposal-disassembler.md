# Proposal: a stronger disassembler in the debugger

Status: **3.1 built** (2026-12-28); 3.2 not built. A standalone task outside the phases of `PLAN.md`, like the
launch arguments. The answers in §5 are the recommended ones, taken as the decisions; change them
before building if they are wrong.

## 1. Problem

The debugger lists 40 instructions from one address, in the CPU's view, and that is all it can do
with them. VICE's monitor, the tool most C64 developers know, can disassemble a range, carry on
where it stopped, read from a chosen bank, save the output, show the instructions the CPU just ran
and guess the call chain. The comparison is in §2.

Success is observable. A developer debugging a KickAssembler program can:

1. list a routine of any length, such as `$C000-$C1FF`, without retyping an address per page;
2. see the code under the ROMs, where the CPU view shows the ROM;
3. save the listing as text, to read or to diff against the source;
4. after a breakpoint, see the last instructions that ran, not only the last bus cycles.

## 2. What VICE does, and what emu-c64 already has

Source read: VICE's `src/monitor/` (`mon_disassemble.c`, `mon_command.c`, `mon_assemble6502.c`) from
its public mirror, `main` branch, version not identified. VICE was not run.

| Feature | VICE | emu-c64 today |
|---|---|---|
| Line format, `*` before undocumented mnemonics | yes | same |
| Label line above, names in operands | yes | yes (`DebuggerModel.named`) |
| Range or count (`d start end`) | yes | fixed 40 |
| Continue after the last line (the "dot address") | yes | no |
| Source bank (cpu, ram, rom, io, cartridge) | `bank` | CPU view only |
| Output as text | yes (the monitor is text) | no |
| Executed-instruction history | `chis` | bus-cycle trace only |
| Call chain, best guess | `bt` | no |
| Inline assembler | `a` | no |
| Expression conditions, load/store/exec, ignore count, enable/disable | yes | one comparison; watchpoints separate |
| Other CPUs, drive CPUs | yes | 6510 only; no drive CPU yet |
| Clickable listing, run to here, current-line highlight | no | yes |

Where emu-c64 is ahead (the interactive listing, cycle and frame stepping, the bus overlay) nothing
changes.

## 3. Proposed scope

Three groups, in the order they should be built. Each can ship alone.

### 3.1 Listing control (recommended first)

- **Count.** A field next to Address: 10 to 500 instructions, default 40. The snapshot grows with
  it. A listing over 40 lines is fetched once per navigation, not refreshed ten times a second
  (§5, decision 3).
- **Next page.** `▶` after the last line lists from the address after it. `◀` goes back by the
  page's byte length rounded to an instruction start that is **guessed** (a 6502 listing cannot be
  walked backwards exactly), so the first version offers forward only.
- **Source.** A picker, "As the CPU sees it" or "RAM only", the same two views the Memory tab has.
  This needs `c64_machine_disassemble` to take a `C64MemoryView`; ROM-only and I/O-only views are
  not proposed, since the machine has no such C API yet.
- **Save Listing…** Writes a range, `$C000-$C1FF`, as text to a file chosen with the panel, one line
  per instruction:

  ```text
  C000  A9 00     LDA #$00
  C002  8D 20 D0  STA border
  ```

  With a label file loaded, a label line goes above and operands carry names, as on screen. The
  range may be up to the whole 64 KiB; the worker produces it in chunks so no command runs long.

C changes: one parameter added to `c64_machine_disassemble`, and the API version bumped if
`docs/c-api.md` says that is required. The text format stays in Swift, so no formatting is added to
the core.

### 3.2 Instruction history and call chain

- **History.** A ring of the last 256 instruction starts: address, the instruction's bytes, and the
  cycle. It is recorded only while a "Record instructions" switch is on, like the bus-cycle trace,
  so the cycle loop pays nothing otherwise. The bytes are stored at the time, because the code may
  have changed since; the listing is made from them with the same `m6502_disassemble`. A Trace-tab
  section shows them, newest at the bottom, and Save Trace includes them.
- **Call chain.** Read the stack page and list the words that are a return address, meaning the
  byte three before it is `$20` (JSR). It is a guess and says so in the window: a program that
  pushes addresses itself, or uses RTS tricks, shows wrong frames. It is read-only and sits in the
  Chips or Code tab.

C changes: a bounded ring in `debug.c` (preallocated), fed at an instruction boundary. It must stay
out of the audio path and cost nothing when off, and `AGENTS.md` §4 requires a test that proves the
second.

### 3.3 Not in this proposal

- **Inline assembler.** A real feature with its own grammar, error messages and undo. Worth a
  proposal of its own; `debugger.md` already lists it as missing.
- **Expression conditions** (`A==$10 && @io:$d020==$f0`) and the checkpoint extras (enable/disable,
  ignore count, a command on hit). A parser for them is the same size as the launch-argument parser;
  it deserves the same care.
- **Other CPUs and drive CPUs.** The 1541 does not exist in the debugger yet.
- **Walking the listing backwards exactly.** Impossible without code-flow analysis.

## 4. Where the code goes

| Layer | Change |
|---|---|
| `Packages/M6502` | None: `m6502_disassemble` already does the decoding. |
| `Packages/C64Core/.../machine/debug.c`, `C64Core.h` | `c64_machine_disassemble(..., view, ...)`; in 3.2 an instruction ring and its read API. |
| `macos/EmuC64/Bridge/Debugger.swift` | `DebugRequest` gains `count` and `ramView` for code; `DebugSnapshot` gains the history. |
| `macos/EmuC64/Models/DebuggerModel.swift` | Listing text and its range, the saving, and next page. The label naming stays where it is. |
| `macos/EmuC64/Views/DebuggerView.swift` | The count field, the source picker, `▶`, Save Listing…, the history section. |
| Docs | `debugger.md`, `debugger_use.md`, `c-api.md`, `release-notes.md`. |

Machine mutation still goes through the worker; the saving is a read, done there in chunks.

## 5. Decisions

1. **Paging is forward only** in the first version. Backwards would show a guessed start and could
   mislead.
2. **Save Listing takes two address fields**, as VICE's `d start end` does, with the current
   listing's start and end as defaults.
3. **A listing over 40 lines is fetched once per navigation.** Follow PC keeps the 40-line live
   listing refreshing as now.
4. **The listing has a RAM-only source**, as the Memory tab does. It matters for code that runs from
   RAM under a ROM, and it costs one parameter on `c64_machine_disassemble`.
5. **3.1 is built first, 3.2 after 3.1 has been used.** They are independent.

## 6. Tests

- C (`tests/unit/test_debug.c`): the RAM view reads the RAM under a ROM while the CPU view reads the
  ROM; the instruction ring keeps the last 256, in order, with the bytes as they were when the code
  later changes; the ring costs one branch when off; the call-chain guess on a built stack, and on
  a stack with no JSR in it.
- Swift (`DebuggerModel`): next page starts after the last line; Save Listing writes the expected
  text for a known range, with and without labels; a range wider than the chunk; an unreadable
  destination reports the error.
- Not testable here: how the window looks. It is checked by hand and described in the report.

## 7. Risks

- **The history's cost.** It must not slow the cycle loop when off. A measurement before and after,
  with the switch off, goes into the report, as the performance notes in `docs/release.md` do.
- **The call chain is a guess.** It is labelled as one. Anything that reads as fact would be wrong
  for a program that manipulates the stack.
- **The snapshot's size** grows with a long listing; question 3 keeps it bounded.
- **Scope.** `AGENTS.md` asks for the smallest design. 3.1 alone is the smallest piece that meets the
  first three success points.
