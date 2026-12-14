# Media formats

The app reads the file and passes its bytes to the core, which validates them and copies what it
keeps. Only PRG is supported so far; D64, TAP and CRT follow in Phase 7.

## PRG

Two bytes of load address, low byte first, then the bytes that belong there.

Refused: fewer than three bytes, or data that would pass `$FFFF`.

Loading (`c64_machine_load_prg`):

- The bytes go to RAM, including the RAM under BASIC, KERNAL, character ROM and I/O. No chip
  register is written. Addresses `$0000` and `$0001` reach the RAM hidden by the processor port.
- `$AE/$AF` are set to the end address, as a KERNAL `LOAD` does.
- A program that loads at `$0801` counts as BASIC: BASIC's end-of-program pointers (`$2D` to `$32`)
  are set too. A BASIC program saved from another start address is not relinked and counts as
  machine code.

In the app, opening a PRG (File > Open Program, Open Recent, or dropping it on the window) power
cycles the machine, runs it unpaced until BASIC is at its prompt (`$9D` is `$80`), loads the
program and, for BASIC, types `RUN`. For machine code it reports the load address; the user starts
it with `SYS`. A file that is refused leaves the machine as it was.

Recent files are kept as plain paths under `media.recent` in `config.json`. The app is not
sandboxed, so no security-scoped bookmarks are needed.

A custom KERNAL or BASIC that never sets `$9D` to `$80` cannot take programs: the load gives up
after about ten seconds of emulated time.
