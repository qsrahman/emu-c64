# Using the debugger

A hands-on guide. For the full list of what the debugger shows and the exact rules for breakpoints
and watchpoints, see [debugger.md](debugger.md).

## Open it

**Debug > Show Debugger** (⌥⌘D), or the Debugger button in the toolbar. The window needs the machine powered on; with it off you see
"The machine is off". Power it on from the main window and the debugger fills in. It refreshes
about ten times a second, and the machine keeps running while it is open.

Every address field takes hexadecimal, with or without a `$`: `D020` and `$D020` are the same.

## The window

```
 Continue/Pause  Step  Step Over  Step Out  Step Cycle  Frame  Soft Reset      Bus overlay  Load Labels…
 PC $E5CD  A $00  X $00  Y $00  SP $F6  NV-BDIZC 00100100                    cycle 1234567
 ┌ Code ──────────────────────────┐ ┌ Memory | Chips | Trace ─────────────────────────┐
 │ Address [__] [Follow PC] [Save…]│ │                                                  │
 │ [CPU view ▾] Lines [40]      ▶ │ │                                                  │
 │ ○ $E5CD  A5 C6  LDA $C6   ⤷ ⏭ │ │                                                  │
 │ ...                            │ │                                                  │
 │ Breakpoint [____] [Add] [Clear]│ │                                                  │
 │ Watch [____] ☐Read ☑Write [Add]│ │                                                  │
 └────────────────────────────────┘ └──────────────────────────────────────────────────┘
```

- **Top bar:** run control. The buttons are greyed out while the machine is off.
- **Register line:** PC, A, X, Y, SP, the flags as `NV-BDIZC` (a `1` means set), and the CPU's cycle
  count. You can select and copy the text.
- **Code (left):** the disassembly, starting at the instruction under way. The highlighted line is the
  one the CPU will run next.
- **Memory, Chips and Trace (right):** three tabs.

## Run control

| Button | Shortcut | Does |
|---|---|---|
| Pause / Continue | | Stops or resumes the machine. Pause can stop in the middle of an instruction. |
| Step | ⌘' | Runs one instruction, then stops. |
| Step Over | ⇧⌘' | Like Step, but a `JSR` runs until it returns. |
| Step Out | ⌥⇧⌘' | Runs until the current subroutine or interrupt handler returns. |
| Step Cycle | ⌥⌘' | Runs one clock cycle. Useful to watch what a single bus access does. |
| Frame | ⌃⌘' | Runs to the end of the current video frame. |
| Soft Reset | | Resets the machine, as the main window's button does. |

Stepping while the machine runs pauses it first. The picture in the main window only changes when a
frame completes, so single steps do not redraw it.

## Look at the code

- **Follow the CPU:** the listing follows PC. Press **Follow PC** to return to it.
- **Look elsewhere:** type an address in the Address field and press Return. The listing stays there
  until you press Follow PC. Any address works, such as a KERNAL routine.
- **Lines:** type a count from 10 to 500 in the Lines field and press Return. It applies when the
  listing is moved off the PC; following the PC always lists 40. A long listing is made once, not
  refreshed with every status.
- **Next page:** the ▶ button lists the instructions after the last one shown.
- **Source:** "As the CPU sees it" lists what the CPU reads, so a ROM shows as the ROM. "RAM only"
  lists the RAM under the ROMs and I/O, for code that runs from RAM beneath a ROM.
- **Save Listing…:** asks for a first and a last address (the listing's own are filled in), then a
  file. It writes one line per instruction, from the first address to the one that starts at or
  before the last, in the source chosen:

  ```text
  C000  A9 00     LDA #$00
  C002  8D 20 D0  STA border
  ```

  With labels loaded, a label line goes above an instruction and operands carry the names, as on
  screen. A range may be the whole 64 KiB; it ends at `$FFFF` and does not wrap.
- **Follow a jump:** a `JMP`, `JSR` or branch line has a small arrow button. It lists the code at the
  target.
- **Run to here:** the ⏭ button on a line runs until the CPU reaches that line, or until an earlier
  breakpoint stops it.

## Breakpoints

A breakpoint stops the machine when the CPU is about to run the instruction at that address.

- **Click the circle** at the left of a line. It turns red.
- Or type an address in the **Breakpoint** field and press Return or Add.
- A set breakpoint appears as a `$XXXX ✕` button under the field; click it to remove it.
  **Clear All** removes every one.

Breakpoints are saved: they survive closing the window, powering off and relaunching the app. One in
the KERNAL will stop the next power on, so remove it when you are done.

A breakpoint is checked between instructions, so it can't stop in the middle of one. If an interrupt
is due at the same moment, the interrupt routine runs first, and the same breakpoint stops again when
you return from it.

### Stop only when something is true

Fill in **When** next to the Breakpoint field before pressing Return: `A=05`, `X!=10`, `Y<80`,
`SP>F0` or `$D020=0E`. Values are hexadecimal. The condition shows in red on the line. A condition
that cannot be read stays in its field, and no breakpoint is added.

### Stop on an interrupt or a raster line

Next to **Break on**, tick **IRQ** or **NMI** to stop at the start of the handler, or type a line
number (decimal) in **Raster line** and press Return. Empty the field and press Return to turn it off.

## Change registers

While paused, press **Edit…** on the register line, change PC, A, X, Y, SP or P, and press Return or
Apply. If the CPU is part way through an instruction, press Step first.

## Watchpoints

A watchpoint stops the machine after an instruction that reads or writes a chosen address.

1. Type an address, or a range such as `D400-D418`, in the **Watch** field.
2. Tick **Read**, **Write** or both. At least one must be on.
3. Press Return or **Add**.

Remove one by clicking its `✕` button. When one hits, an orange line under the fields names the
instruction and the value. The listing has already moved past that instruction.

Dummy accesses of the 6502 and instruction fetches count. VIC-II fetches do not, nor do reads and
writes of `$0000` and `$0001`.

## Memory tab

- **Address and Go:** shows 256 bytes from that address, as hex and ASCII (`.` for anything that is
  not printable). **◀** and **▶** move by a page.
- **RAM only:** off, you see memory as the CPU sees it, with ROM and I/O banked in as the machine has
  them set. On, you see the RAM underneath.
- **Bytes search:** type bytes in hex separated by spaces, such as `4C 00`, then **Find Next**. The
  view jumps to the match.
- **Edit:** while paused, each row is a text field. Change bytes in it and press Return. Only the
  bytes you changed are written. A row must keep its 16 bytes. Writing to `$D000–$DFFF` with RAM
  only off changes a chip register, and the tab warns you.

## Chips tab

Read-only sections for banking and the memory map, the VIC-II, both CIAs, the SID and the serial bus
lines the C64 drives. They update while the machine runs, and are most useful when paused.

## Trace tab

1. Tick **Record bus cycles**.
2. Run or step the machine.
3. The tab lists the last 256 bus cycles, newest at the bottom.
4. **Save Trace…** writes everything recorded (the last 4096 cycles) to a text file.

Turn recording off when you don't need it.

## Labels

**Load Labels…** reads a symbol file so addresses show as names in the listing. It reads VICE
`al C:c000 .name` lines and `name = $c000` lines, up to 1 MiB. The path of the last file is
remembered. `--labels FILE` at launch loads one for that run only ([launch-arguments.md](launch-arguments.md)).

## Bus overlay

The **Bus overlay** switch tints the picture in the main window: red where the VIC-II holds the bus
(badlines, sprite fetches), yellow where the CPU writes. It changes nothing in the machine, but it
also shows up in screenshots taken while it is on.

## Worked examples

### Stop when the border colour changes

1. At the BASIC prompt, open the debugger.
2. In **Watch**, type `D020`, tick **Write** only, press Add.
3. In the main window, type `POKE 53280,5` and press Return.
4. The machine pauses. The orange line under the Watch fields says which instruction wrote what, such
   as `$B82A wrote $05 to $D020` (an `STA` in BASIC's POKE routine). The listing has moved past it, to
   the `RTS` at `$B82C`. On the Chips tab, the "VIC-II registers" section shows `05` first in the
   `$D020` row.
5. Remove the watchpoint with its ✕ and press **Continue**.

### Find who writes to the SID

Watch `D400-D418` for writes. Start the program. The first hit tells you which instruction, and the
listing shows the code around it.

### Step through a routine

1. Pause, then type the routine's address in the code Address field.
2. Click the circle on its first line to set a breakpoint, then press **Continue**.
3. When it stops, use **Step** (⌘') to go one instruction at a time, and **Step Over** (⇧⌘') on a
   `JSR` you do not want to enter.
4. Watch A, X, Y and the flags in the register line change.

### Look at the screen memory

Memory tab, address `0400`, RAM only on. Typing on the C64 changes the bytes there. Screen codes are
not ASCII: digits and spaces look right in the ASCII column, letters show as dots.

## Not there

Conditional watchpoints, an assembler, and drive or cartridge state. See
[debugger.md](debugger.md) for the list.
