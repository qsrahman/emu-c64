# Media formats

The app reads the file and passes its bytes to the core, which validates them and copies what it
keeps. PRG and D64 are supported so far; TAP, CRT, T64 and P00 follow in Phase 7.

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

In the app, opening a PRG (File > Open, Open Recent, or dropping it on the window) power
cycles the machine, runs it unpaced until BASIC is at its prompt (`$9D` is `$80`), loads the
program and, for BASIC, types `RUN`. For machine code it reports the load address; the user starts
it with `SYS`. A file that is refused leaves the machine as it was.

Recent files are kept as plain paths under `media.recent` in `config.json`. The app is not
sandboxed, so no security-scoped bookmarks are needed.

A custom KERNAL or BASIC that never sets `$9D` to `$80` cannot take programs: the load gives up
after about ten seconds of emulated time.

## D64

A sector dump of a 1541 disk: 35 tracks of 256-byte sectors, 683 in all (174848 bytes), optionally
followed by one error code per sector (175531 bytes). Tracks 1–17 have 21 sectors, 18–24 have 19,
25–30 have 18 and 31–35 have 17.

| Where | What |
|---|---|
| Track 18, sector 0 | block map: free counts at `4 × track`, disk name at `$90`, ID and DOS type at `$A2` |
| Track 18, sector 1 on | directory: eight 32-byte entries a sector, chained |
| Entry `+2` | type in bits 0–2 (DEL, SEQ, PRG, USR, REL), bit 6 locked, bit 7 closed; 0 is deleted |
| Entry `+3`, `+4` | the file's first track and sector |
| Entry `+5` | name, 16 bytes padded with `$A0` |
| Entry `+30` | size in blocks, low byte first |

Every data sector starts with the track and sector of the next. A track of 0 ends the file, and the
second byte is then the index of the last byte used.

Refused: any other length, including 40-track images. A file is refused if its chain leaves the
disk, loops, ends without a length, or passes a sector whose error code is above 1. A directory
whose chain is broken lists what was found and is flagged.

**This is not a disk drive.** The image is read by the host. The machine cannot see it, `LOAD"$",8`
does not work, and software that loads more from the disk, uses a fast loader or checks copy
protection will not run. That needs 1541 emulation (Phase 9).

The image is never written. 40-track images and writing are not implemented.

In the app, opening a D64 shows its directory in the Disk window (File > Show Disk). Double-clicking
a PRG there power cycles the machine and loads it as above. Other file types cannot be run.
Graphics characters in names are shown as `·`.
