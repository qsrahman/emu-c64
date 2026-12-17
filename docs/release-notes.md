# Release notes

## Next version (after 0.7.4)

- Core: a 1541 drive as a computer of its own on the serial bus, with its CPU, RAM, ROM and two VIA
  6522 chips. The real DOS boots and answers over the bus. There is no disk behind it yet, and the
  app does not use it yet, so nothing changes for the user. Save states are refused while a drive is
  attached.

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
