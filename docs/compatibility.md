# Compatibility

What Emu C64 runs, how far that has been tested, and what to try when something does not work.

**It is not cycle-accurate, and no claim of general C64 compatibility is made.** Some software will
not run.

## Machine

| | Emulated |
|---|---|
| Video | PAL (6569) or NTSC (6567R8) |
| Sound | SID 6581 or 8580, approximated |
| I/O | two 6526 CIAs, keyboard, two joystick ports |
| Memory | 64 KiB, no expansion |

The 1541 is emulated as a computer of its own (byte-accurate disk, not bit-accurate) and runs the
real DOS. A 1351 mouse and paddles work on either port. Not emulated: datasette, cartridges,
pointing with a light pen (the VIC-II's latch works), user port and REU. The 6567R56A, 8565/8562 and 6526A revisions are not modeled.

## Files

| Format | Support |
|---|---|
| PRG | loaded and, for BASIC, run |
| P00 to P99 | the same, as programs; `S00`, `U00` and `R00` are not opened |
| D64 | 35, or 40 to 42 tracks, with or without error codes: listed, and one program at a time run from it, or put in the 1541 |
| T64 | listed, and one program at a time run from it |
| TAP, CRT | not yet |

See [media formats](media-formats.md) for what each parser checks. Finder can open PRG, D64, T64 and
`P00` to `P09` files in the app.

A D64 or T64 opened with File > Open (with the drive off) is read by the app, not by the machine. To load from it as a
real machine would, turn on the 1541 (Settings > Machine) and put the D64 in the drive
(Drive > Insert Disk). Then `LOAD"$",8` and `LOAD"*",8,1` work with the real DOS (checked against
a user-supplied 1541 ROM with Wild Snake Boa and Retaliate CE), and `SAVE`, `SCRATCH` and `NEW` write
to the file. Fast loaders, copy protection, 40-track tricks that rely on the error table, and anything
that times the disk's bits will not run. T64 cannot go in the drive.

### From the 1541

Tried on 2026-12-17 on the core, PAL with a 6581, the 1541 ROM supplied by the user, typing
`LOAD"*",8,1` and `RUN` at the prompt with the disk in the drive and following each for a short time. The programs
that are only PRGs were put on a new D64 with a small script, so these show the drive and DOS, not
the games.

| Disk | Result |
|---|---|
| Wild Boa Snake | loads and reaches its title (about a minute at real speed) |
| Retaliate CE | loads and reaches its title; **Load Game** loads the game from the disk and shows the score board; DX Edition shows only its advertisement |
| Tiny Bubbles, as a PRG on a disk | loads, which it could not from the Media window, and reaches the playing field |
| Astroblast, Crowboy, MineCave, RetroSnake, T-Rex 64, Space Shooter, as PRGs on disks | each loads and reaches its title or menu |
| a disk with one program (Airwolf) | `LOAD"$",8` lists it with its block count |

Tiny Bubbles and Retaliate CE were also run in the app, on 2026-12-18, with warp on. Each loaded from the
drive with Drive > Load First Program and reached the playing field or the title and menu, and the
drive's light and track showed. In Retaliate, **Load Game** (with a keyboard joystick on port 2, Space
as fire) loaded the game from the disk and started it; the joystick tap reached the program as fire
held for 20,000 cycles. Sound was not checked.

Not tried: fast loaders, copy-protected disks, multi-disk programs, 40-track disks with an error
table, anything that writes (beyond `SAVE`, `SCRATCH` and `NEW`).

## Test results

[Timing](timing.md#test-programs) has the VICE test suite results by group: 811 of 1000 applicable
programs passed on 2026-12-21. [CPU](cpu-6510.md#validation) has the processor's test suites, and
which undocumented opcodes are exact, approximate or unstable.

## Software tried

| Software | Source | Tried as | Result |
|---|---|---|---|
| Soulless (PAL) | [GeorgRottensteiner/Soulless](https://github.com/GeorgRottensteiner/Soulless) | PRG; D64 and T64 built around it | reaches the title screen; not played through, sound not checked |
| Retaliate CE 1.0.0 | [lvcabral/retaliate64](https://github.com/lvcabral/retaliate64) | first program of the D64 | title and menu; **Load Game** gives LOAD ERROR without the drive. With the 1541 it loads the game from the disk (see below) |
| Wild Boa Snake 1.0 | [tstamborski/Wild-Boa-Snake](https://github.com/tstamborski/Wild-Boa-Snake) | first program of the D64 | plays with joystick 2 |
| Astroblast 0.6.0 | [nealvis/astroblast](https://github.com/nealvis/astroblast) | PRG | plays; menu by keyboard |
| T-Rex 64 1.0.2 | [maciejmalecki/trex64](https://github.com/maciejmalecki/trex64) | PRG | plays with joystick 2 |
| MineCave 2.0 | [chaozznl/MineCave](https://github.com/chaozznl/MineCave) | PRG | reaches the game screen with joystick 1 |
| Space Shooter | [lvcabral/spaceshooter](https://github.com/lvcabral/spaceshooter) | PRG | plays with joystick 2 |
| Crowboy demo | [de-mux/c64-crowboy-demo](https://github.com/de-mux/c64-crowboy-demo) | PRG | plays with joystick 2 |
| RetroSnake 1.0 | [gorkinovich/RetroSnake](https://github.com/gorkinovich/RetroSnake) | PRG | plays with the keyboard |
| Tiny Bubbles 1.0 | [SPixs/TinyBubbles](https://github.com/SPixs/TinyBubbles) | PRG | **does not start**: it starts itself by overwriting the stack while the KERNAL's `LOAD` runs, which needs a disk drive. Started by hand at `$0120` in a test harness, it plays. From a disk in the 1541 it loads and starts |

The nine rows after Soulless were run on 2026-12-16 on the core alone, not through the app, as PAL with
a 6581 and scripted input. Each was followed for a short time only: none was played through, and no
sound was checked.

Some were then tried in the app. Wild Boa Snake ran from its D64, Space Shooter started a game when
Space (fire) was held, and Tiny Bubbles brought up the warning that it loads over the stack.
Astroblast, which loads at `$0800`, was not started automatically; the loader now counts such a program
as BASIC. Sound was not checked in the app either. The Start button in the notice for a machine-code
program typed `SYS 49152` for a small test program and BASIC came back to READY. For Tiny Bubbles it
jumps to `$0120`, where the game then starts and shows its game screen.

All nine also run as NTSC with a 6581: the same screens come up, Wild Boa Snake and RetroSnake play,
and sound was captured to WAV files, not listened to.

D64 images from other sources have been opened; the T64 and P00 parsers have only been tried with
files built for testing.

## Accessibility

Toolbar buttons, the Save States window (headings and buttons that each name their slot), the
on-screen keyboard and the Firmware Manager have VoiceOver labels, and the short confirmations after
saves, loads and rewinds are announced. The status bar under the picture gives the machine's state (running,
paused, speed, warp, sound, drive). The emulated screen is a picture and cannot be read aloud; the display appears as an
image named "Commodore 64 display" whose value is the machine's state. This has been
checked in the accessibility tree, not with VoiceOver in use. The first-run firmware sheet has been
opened: each ROM's state is there as text, and Show ROM Folder in Finder opens Finder.

## Macs

Apple silicon only. macOS 14 is the deployment target; it has been used on macOS 27, and its tests run
on macOS 15 in CI. Version 0.7.0 and earlier crash on launch on macOS 15.

## Troubleshooting

| Problem | Try |
|---|---|
| "To power on, add your ROM files" | A firmware image is missing or the wrong size: see [ROMs](roms.md) |
| A game ignores the joystick | Most read port 2. **Settings > Input**: set port 2 to Keyboard or Game controller |
| The emulator stops when you switch apps | **Settings > Machine**: turn off Pause while in the background |
| Typing gives odd characters while firing | A real C64 does that too: joysticks share lines with the keyboard |
| Arrows and Space do not type | A port is set to Keyboard joystick; set it to something else |
| A game stops at "loading" | Turn on the 1541 drive in **Settings > Machine** and put the game's D64 in it (**Drive > Insert Disk**); tape and fast loaders are not supported |
| A machine-code program does nothing | Choose Start in the notice, which types `SYS` and the load address; if the program starts elsewhere, type `SYS` and its entry address |
| A BASIC program freezes at `INPUT#15` or `GET#15` | The drive is off, so nothing answers on device 8 and the KERNAL keeps waiting for it. Turn the drive on in **Settings > Machine** and power on again |
| Wrong speed or a broken picture | Check the video standard in **Settings > Machine**: much software is PAL only |
| Finder opens another app | In Finder, **Get Info > Open with > Emu C64** |
| No sound | Check **Mute** and the volume; **Settings > Diagnostics** shows audio underruns |

When reporting a problem, give the file, where it came from, PAL or NTSC, the SID model and what you
saw.
