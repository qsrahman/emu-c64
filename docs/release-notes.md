# Release notes

## Unreleased

- **Debugger listing control.** The Code pane has a line count (10 to 500), a source picker (as the
  CPU sees it, or the RAM under the ROMs), a next-page button and **Save Listing…**, which writes an
  address range as text. `c64_machine_disassemble` takes a `C64MemoryView`.

## 0.7.19

The CPU is now [mos65xx](https://github.com/qsrahman/mos65xx).

- The C64's and the drive's 6502 come from mos65xx, copied into `Packages/M6502`. Pictures, sound
  and the drive behave as before in every comparison run.
- **Save states made by earlier versions cannot be loaded.** The CPU's saved state has a new layout.
- ANE (`$8B`) uses `$EE`, as LXA did. The result differs from before only in bit 0 of A, and only when
  A bit 0 is 0 and X bit 0 and the operand's are 1.
- The debugger's **Jump**, **Set Registers** and the PRG start run the instruction under way to its end first (a few
  cycles), because the CPU cannot drop an instruction half done.
- The disassembler's text for some undocumented opcodes changed: `KIL`, `XAA`, `AHX`, `AXS` and `USBC`
  replace `JAM`, `ANE`, `SHA`, `SBX` and `SBC`, and unstable ones carry a note such as ` ; unstable`.

## 0.7.18

Launch arguments, and a Debugger button.

- Version 0.7.17 was not published on its own; its changes (below) are in this release.
- The toolbar has a Debugger button, which does the same as **Debug > Show Debugger**.
- The app can be started from a terminal with a file and settings for that run, such as
  `--ntsc`, `--disk` and `--mute`. See [launch-arguments.md](launch-arguments.md). They are not
  saved to `config.json`.
- Fix: started with a file on the command line by a script or another app, the window did not
  appear until the app was clicked in the Dock. AppKit took the file for a document to open; the
  app now opens it from its own launch arguments.
- Started with a file, disk, state or labels on the command line, the app now comes to the front,
  where macOS left it behind the program that started it, such as an editor.
- `--labels FILE` loads debugger labels (from KickAssembler's `-vicesymbols`, ld65's `-Ln`, …) at
  launch, for that run only.

## 0.7.17

A toolbar button to open files, and a small CPU fix.

- The toolbar has an Open button, which does the same as **File > Open…**.
- Fix: when the video chip stops the CPU just before an SHA, SHX, SHY or TAS write that crosses a
  page, the read before the write now uses the same address as on the chip.

## 0.7.16

More accurate sound, and your own keyboard mappings.

- Sound: the SID's noise generator now behaves much more like the chip: other waveforms combined with
  it wear it away, the test bit refills it slowly, and it shifts two cycles late. The 8580's sawtooth
  and triangle are a cycle late, as on the chip. The VICE SID test programs now pass 147 of 167
  (before, 34).
- Fix: the VIC-II's memory refresh reads count down as on the chip, which a program can see on the
  data bus.
- Keyboard: **Settings > Input > Your own keys** sets any Mac key to press any C64 key.
- The Media window has a Run button, and Return runs the selected program.
- An error message over the picture can be dismissed.
- Save states from this version cannot be opened by older versions; older states still load.

## 0.7.15

More debugger features, and more accurate chips and drive.

- Debugger: Step Out; registers and memory can be edited while paused; breakpoints can have a
  condition; and it can stop on IRQ, NMI or a raster line.
- Fix: the CIA serial port's interrupt timing follows the real chip, including what happens with a
  timer latch of zero and when the port is turned around in mid byte. The VICE CIA test programs
  now pass 121 of 124 (before, 88).
- Fix: sprites around the far right, where the VIC-II is fetching their data, behave as on the
  real chip, which affects some programs that reuse a sprite many times on a line or open the side
  borders.
- Fix: more of the chips' behaviour: graphics mode changes in the middle of a line, the value of
  the undocumented `ANE` instruction, the unconnected bits of the processor port, and the drive's
  unmapped addresses and tracks past the end of the disk image.
- D64 images with 41 or 42 tracks are now accepted.
- Save states from this version cannot be opened by older versions; older states still load.

## 0.7.14

A frame-pacing fix.

- Fix: on a display that refreshes at 60 Hz, NTSC no longer drops about one frame in eighteen. The
  picture is shown in order from a queue of two frames; it costs up to one frame of delay.

## 0.7.13

A window fix, and checks of the CPU against more test suites.

- Fix: the Debugger, Media, Save States, Keyboard and Settings windows no longer open again at the
  next launch when the app was quit with them open and its windows kept.
- Settings > Machine: the notes under some options are tooltips now.
- Docs: a how-to guide for the debugger, `docs/debugger_use.md`.
- Tests: an opt-in runner for Tom Seddon's 6502 tests (decimal mode and the stable undocumented
  opcodes); M6502 passes all 60.

## 0.7.12

A small CPU fix.

- M6502: an NMI edge in the first six cycles of reset is dropped, as on the netlist, in place of
  being taken after the first instruction. An edge from the seventh cycle on is taken after the
  first instruction, as before.
- States saved by 0.7.11 still load.

## 0.7.11

A status bar, faster disk loading, a tidier Settings window, and more accurate video and drive
timing. The VICE test programs, now with the drive's among them, pass 770 of 1000 (0.7.9 passed 710
of 958). The speed, sound and frame measurements are in [the release checks](release.md).

- The picture is drawn as often as the display refreshes, so a ProMotion display no longer misses
  about one NTSC frame in eighteen.
- Settings > Diagnostics also shows the frames shown and skipped, and pictures put off.
- Other windows (Media, Save States, Debugger, Keyboard, Settings) open over the main window.
- Closing the emulator's window quits the app.
- Settings > Firmware shows one line for each ROM; its path, size and SHA-256 are behind a triangle.
- Powering on without the ROMs opens Set Up Firmware with a short message, in place of a list of
  file paths.
- A status bar under the picture shows the machine's state, speed, warp, sound and the drive's
  light, disk and track, in place of the window's subtitle and the drive light over the picture.
- The toolbar's Speed menu can be used while the machine runs.
- The emulator warps while the 1541's motor runs, so disks load faster. Settings > Machine turns
  this off (`warp_on_drive_motor` in the `general` object of `config.json`).
- VIC-II: the vertical border behaves as on the chip where the side border is open, a bottom line
  match closes it even if the row count changes back, and a sprite disabled before its display
  starts is not shown.
- VIC-II sprites: collisions are reported a cycle later, a `$D017` write in cycle 55 counts, and a
  multicolor change in the middle of a sprite draws as on the chip.
- 1541: the VIA timers, PB7 and the serial bus timing now match the VICE VIA tests, and the
  write-protect sensor reads "not protected" with no disk in. The drive tests now run, and
  34 of 40 pass.
- States saved by 0.7.9 still load. States saved by 0.7.11 do not load in older versions.

## 0.7.9

More accurate CPU and sound timing. The VICE test programs that pass went from 674 to 678 of 793,
and the SID programs, now run as well, pass 32 of 165.

- CPU: interrupts arriving during branches, during BRK and interrupt entry, and while the VIC-II
  holds the CPU are timed as on the 6502, and a held indexed read uses the corrected address.
- SID: envelope timing matches the chip to the cycle in most tests, ring modulation had its
  modulating bit inverted, the oscillators start at their power-on value, and a voice with no
  waveform holds its last output until it drains.
- States saved by 0.7.8 still load. States saved by 0.7.9 do not load in older versions.

## 0.7.8

More accurate timing. The VICE test programs that pass went from 601 to 674 of 793.

- CIA: the time of day clock and alarm, queued serial output and two timer corner cases behave as on
  the 6526.
- CPU: an interrupt request is seen while the VIC-II holds the CPU.
- VIC-II: mid-line changes of graphics mode and of sprite priority, expansion and multicolor show
  within the cycle they are made in; the light pen latch works; clearing `DEN` at the start of line
  51 no longer keeps the screen closed.
- States saved by 0.7.7 still load. States saved by 0.7.8 do not load in older versions.

## 0.7.7

- No change to the app. The keyboard joystick setting is described in the input notes.

## 0.7.6

- The Media window says whether the listed disk is in the drive, and lists it again after the drive
  has written to it. Drive > Show Disk in Finder reveals the disk's file.
- Settings > Diagnostics shows the drive's CPU and head while a drive is attached.
- A quick joystick tap (press and release within a few milliseconds) is now seen by the program, as a
  quick key press already was.

## 0.7.5

- A 1541 disk drive. Turn it on in Settings > Machine (it needs your 1541 ROM, exactly 16 KiB), then
  use the Drive menu: Insert Disk, New Blank Disk, Eject, Write Protected, Load First Program (types
  `LOAD"*",8,1` and `RUN` for you), and Next or Previous Disk for a game with several disks.
- With the drive on, opening a D64 (File > Open, Finder or drop) puts it in the drive instead of only
  listing it. `LOAD"$",8` and `LOAD"*",8,1` work with the real DOS, and so do `SAVE`, `SCRATCH` and
  `NEW`; what the drive writes is saved to the D64 file. A light and the track show in the window.
  Programs that load more from disk, like Retaliate's Load Game, now work.
- The disk in the drive and the swap list are remembered between launches (the last 10 disks;
  Drive > Clear Disk List empties it).
- The drive is a second computer in the core (CPU, RAM, ROM, two VIA 6522 chips, GCR disk), so it is
  also in save states, which carry the disk with them. Fast loaders, copy protection and tape are
  not supported.

## 0.7.4

- A Start button in the notice for a program that is not BASIC: it starts the program at its load address.
  A program that loads over the stack, like Tiny Bubbles, starts this way too.

## 0.7.3

- A speed setting of 50%, 100% or 200% (Machine > Speed, or Settings), remembered between launches.
  The sound is lower or higher with it. The toolbar has a Speed menu too.

## 0.7.2

- Programs that load at `$0800`, one byte below BASIC, now run by themselves.
- A warning when a program loads over the stack, as one does that starts itself from disk.

## 0.7.1

- Fixed a crash on launch on macOS 15, present in 0.7.0 and earlier.

## 0.7.0

Emu C64 is a Commodore 64 emulator for macOS. It brings no firmware: supply your own BASIC, KERNAL
and character ROMs ([ROMs](roms.md)).

### Requirements and testing

- macOS 14 or later on Apple silicon. Intel Macs are not supported.
- Developed on macOS 27. It has not been run on macOS 14, and 0.7.0 and earlier crash on launch on macOS 15.
- The build is ad hoc signed and **not notarized**, so Gatekeeper blocks it at first on another Mac.
  Try to open it, then choose **Open Anyway** under **System Settings > Privacy & Security**. On
  macOS 14 you can instead right-click the app and choose Open.

### What it does

- PAL and NTSC machines with a 6581 or 8580 SID.
- Keyboard, two joystick ports (keyboard or game controller) with autofire, and a 1351 mouse or
  paddles.
- Opens PRG and P00 programs, and runs or saves programs from D64 disk
  images (35 or 40 tracks) and T64 archives.
- Save states with thumbnails, ten slots and rewind.
- CRT picture effects, screenshots, warp, and pausing in the background.
- A debugger: stepping, breakpoints, watchpoints, disassembly, memory, chips, bus trace and overlay.

### New since 0.6.9

- Read and write watchpoints, on one address or a range.
- Advance by one video frame (Debug > Advance Frame).
- Save the recorded bus cycles to a text file.
- File > Copy Screenshot (⇧⌘C).
- 40-track D64 images.
- Save a program from a D64 or T64 as a PRG file.

### Limitations

- No 1541 disk drive, datasette or cartridges. A D64 or T64 is read by the app, so software that
  loads more files, uses a fast loader or checks copy protection does not run.
- Not cycle-accurate, and the SID is an approximation. Some software will not run.
- No physical game controller has been tried, and audio has not been tried across an output device
  change.
- No ROM revision is recognized: images of the right size are used and labelled unrecognized.

[Compatibility](compatibility.md) has the test results and troubleshooting.
