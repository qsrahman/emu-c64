# Media formats

The app reads the file and passes its bytes to the core, which validates them and copies what it
keeps. PRG, P00, D64 and T64 are supported so far; TAP and CRT follow in Phase 7.

## PRG

Two bytes of load address, low byte first, then the bytes that belong there.

Refused: fewer than three bytes, or data that would pass `$FFFF`.

Loading (`c64_machine_load_prg`):

- The bytes go to RAM, including the RAM under BASIC, KERNAL, character ROM and I/O. No chip
  register is written. Addresses `$0000` and `$0001` reach the RAM hidden by the processor port.
- `$AE/$AF` are set to the end address, as a KERNAL `LOAD` does.
- A program that loads at `$0801`, or at `$0800` with a zero first byte, counts as BASIC: BASIC's end-of-program pointers (`$2D` to `$32`)
  are set too. A BASIC program saved from another start address is not relinked and counts as
  machine code.

In the app, opening a PRG (File > Open, Open Recent, or dropping it on the Run side of the window) power
cycles the machine, runs it unpaced until BASIC is at its prompt (`$9D` is `$80`), loads the
program and, for BASIC, types `RUN`. For machine code it reports the load address and offers
to start it there: Start types `SYS` and the address, which returns to BASIC if the program ends with
`RTS`. A program that loads over the stack, as one does that starts itself during a disk load, is
started by jumping to its load address instead, since BASIC cannot be used after that
(`c64_machine_jump`). A program that starts at another address is started with `SYS` by hand. A file that is refused leaves the machine as it was.

While a file is dragged over the window, two targets are shown:

| Target | PRG, P00 | D64, T64 |
|---|---|---|
| Run | Load, and run if BASIC | Mount and run the first program |
| Load without running | Power cycle and load; no `RUN` | Mount and show the files |

A drop also brings the app to the front.

Recent files are kept as plain paths under `media.recent` in `config.json`. The app is not
sandboxed, so no security-scoped bookmarks are needed.

A custom KERNAL or BASIC that never sets `$9D` to `$80` cannot take programs: the load gives up
after about ten seconds of emulated time.

## D64

A sector dump of a 1541 disk: 35 tracks of 256-byte sectors, 683 in all (174848 bytes), or 40
tracks and 768 sectors (196608 bytes), optionally followed by one error code per sector (175531 or
197376 bytes). Tracks 1–17 have 21 sectors, 18–24 have 19,
25–30 have 18 and 31–40 have 17. The blocks-free count covers tracks 1–35 only, because tools that
use tracks 36–40 keep their block map in different places.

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

Refused: any other length. A file is refused if its chain leaves the
disk, loops, ends without a length, or passes a sector whose error code is above 1. A directory
whose chain is broken lists what was found and is flagged.

**The Media window is not a disk drive.** It reads the image on the host, so the machine cannot see
it. To use a D64 from the machine put it in the 1541 (Drive > Insert Disk, or Insert in Drive in the
Media window); the drive's DOS then reads and writes it, and `LOAD"$",8` works.
A real 1541 is slow, so the emulator warps while its motor runs; turn that off in Settings > Machine
if a game keeps the motor on.

**In the drive.** The image is turned into GCR tracks, 7692 to 6250 bytes by density, with sync marks,
headers and gaps. Reading, `SAVE`, `SCRATCH`, `VALIDATE` and `NEW` work; what the drive writes is decoded
back onto the D64 and saved to the file, atomically, once the motor has stopped, and on eject, power
off and quit. Write Protected in the Drive menu makes the drive refuse writes (`26, WRITE PROTECT ON`).
The error table of a 35- or 40-track image is ignored, and a 40-track image is 40 tracks. The bytes
on a track are modelled, not the bits: software that times flux changes, uses a fast loader, copies
protected disks, or reads half tracks will not work. New Blank Disk writes a formatted D64 named for
the file.

In the app, opening a D64 shows its directory in the Media window (File > Show Media). Double-clicking
a PRG there power cycles the machine and loads it as above; right-click > Save as PRG writes it to a
file, from a D64 or a T64. Other file types cannot be run or saved.
Graphics characters in names are shown as `·`.

## Opening from Finder

`macos/Info.plist` declares PRG, D64, T64 and `P00` to `P09` as documents the app can open, as an
alternate handler. Such a file opens like one chosen in the app.

## P00

PC64's container for a single file: `C64File` and a zero, the 16-byte C64 name, a zero, the record
size for a relative file, then the file as DOS holds it. For a program that is a PRG from byte 26 on.
The extension is `.p00` to `.p99`; the app opens all of them as programs. `S00`, `U00` and `R00`
hold other file types and are not opened.

## T64

An archive of programs made for the C64S emulator. It is not a tape signal (that is TAP).

| Where | What |
|---|---|
| `$00` | signature, starting `C64` |
| `$22` | number of directory slots |
| `$28` | archive name, 24 bytes padded with spaces |
| `$40` on | 32-byte slots |
| Slot `+0` | 1 for a file; 0 is free, others are memory snapshots |
| Slot `+2`, `+4` | load address and end address |
| Slot `+8` | where the data is in the archive |
| Slot `+16` | name, 16 bytes padded with spaces |

The data does not include the load address: that comes from the directory.

Real archives are often wrong, so:

- The end address is frequently `$C3C6` whatever the size. A file is taken to reach to the next
  file's data. The last file takes its recorded length if that fits, else the rest of the archive.
- The count of used slots is ignored: every slot is looked at.
- An archive claiming no slots is read as having one.

Refused: no `C64` signature, more than 16 MiB, or a directory cut short. A file whose data lies
outside the archive is listed but cannot be run. Memory snapshots are not listed.

The layout follows Peter Schepers' format notes; VICE was consulted for the handling of broken
files.

