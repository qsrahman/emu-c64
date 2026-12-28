# Debugger

A step-by-step guide is in [debugger_use.md](debugger_use.md).

Debug > Show Debugger (⌥⌘D) or the Debugger button in the toolbar. It shows copies of the machine that the emulator worker sends about ten
times a second, and everything it does is a command to the worker.

## What it does

| Area | What is there |
|---|---|
| Control | Continue and pause; Step (⌘'), Step Over (⇧⌘'), Step Out (⌥⇧⌘'), Step Cycle (⌥⌘'), Advance Frame (⌃⌘'); soft reset |
| Code | Disassembly from the instruction under way, or from an address typed in, 10 to 500 lines, as the CPU sees it or from the RAM under the ROMs; next page; Save Listing… writes a range as text; breakpoints by address, with an optional condition; stops on IRQ, NMI or a raster line; on each line, run to here, and for a jump, call or branch, list where it goes |
| Registers | PC, A, X, Y, SP and P can be changed while paused; an instruction under way is run to its end first |
| Watchpoints | Stop after an instruction that reads or writes an address, or any in a range such as `D400-D418`; the line under them says which instruction, what value |
| Memory | 256 bytes as the CPU sees them or as the RAM alone; search; editing a row of bytes while paused |
| Chips | Banking and the memory map, VIC-II, both CIAs, SID, and the serial bus lines the C64 drives |
| Trace | The last 256 bus cycles, while "Record bus cycles" is on; Save Trace writes all 4096 recorded |
| Bus overlay | Tints the picture: red where the VIC-II holds the bus, yellow where the CPU writes |
| Labels | Load Labels reads VICE `al C:c000 .name` lines and `name = $c000` lines, up to 1 MiB |

## Behavior worth knowing

- A **breakpoint** stops when the CPU arrives at the address between two instructions, before running
  it. An interrupt due at that moment is taken first, so the same breakpoint stops again on return.
  Breakpoints stay while the window is closed, across power cycles and across launches (they are in
  `config.json` under `debugger`, with the path of the label file loaded last), so one in the KERNAL
  stops the next power on.
- A **condition** compares A, X, Y, SP, P or a byte of memory (`$D020`) with a value by `=`, `!=`,
  `<` or `>`. It is looked at on arrival, before the instruction runs. Up to 64 breakpoints can have
  one.
- **Break on IRQ** and **NMI** stop at the first instruction of the handler; `BRK` uses the IRQ vector
  and stops too. A **raster line** stops at the first instruction boundary after the VIC-II starts
  that line. These three are not kept for the next launch.
- **Step Out** runs until the `RTS` or `RTI` that leaves the current routine, judged by the stack
  pointer. A routine that has pushed bytes and then calls another with exactly those popped can end
  it one level early.
- Only the bytes changed in an edited row are written.
- A **watchpoint** stops when the instruction, or interrupt sequence, that made the access has
  finished, so the listing has moved past it. Every CPU bus access counts, instruction fetches and
  the 6502's dummy accesses included. VIC-II fetches do not, nor does `$0000`/`$0001`, which is
  inside the CPU. Watchpoints are kept like breakpoints.
- **Frame** runs to the next completed video frame, or stops earlier at a breakpoint or watchpoint.
- **Run to here** stops the next time the CPU arrives at that line, or at a breakpoint before it.
- **Pause** stops between any two cycles, so PC may point inside an instruction. The listing starts at
  the instruction's first byte. After loading a state saved mid-instruction, that start is not known
  until the next instruction.
- **Step Over** runs a `JSR` at the usual speed until it returns. A breakpoint inside ends it.
- Stepping while the machine runs pauses it first. The picture changes only when a frame completes.
- Writing in the I/O area changes a chip register, with whatever that causes.
- The **overlay** shows only the cycles that fall inside the picture: most sprite fetches happen in
  the horizontal blanking and are not visible. It also appears in screenshots taken while it is on.
  It never changes what the machine does.

## Not there

Conditional watchpoints, an assembler, and drive or cartridge state (they do not exist
yet). Performance counters are in Settings >
Diagnostics.
