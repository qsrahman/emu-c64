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

Not emulated: the 1541 disk drive, datasette, cartridges, paddles, mouse, light pen, user port and
REU. The 6567R56A, 8565/8562 and 6526A revisions are not modeled.

## Files

| Format | Support |
|---|---|
| PRG | loaded and, for BASIC, run |
| P00 to P99 | the same, as programs; `S00`, `U00` and `R00` are not opened |
| D64 | 35 or 40 tracks, with or without error codes: listed, and one program at a time run from it |
| T64 | listed, and one program at a time run from it |
| TAP, CRT | not yet |

See [media formats](media-formats.md) for what each parser checks. Finder can open PRG, D64, T64 and
`P00` to `P09` files in the app.

A D64 or T64 is read by the app, not by the machine. `LOAD"$",8` does not work, and software that
loads further files, uses a fast loader or checks copy protection will not run.

## Test results

[Timing](timing.md#test-programs) has the VICE test suite results by group: 603 of 793 applicable
programs passed on 2026-12-14. [CPU](cpu-6510.md#validation) has the processor's test suites, and
which undocumented opcodes are exact, approximate or unstable.

## Software tried

| Software | Source | Tried as | Result |
|---|---|---|---|
| Soulless (PAL) | [GeorgRottensteiner/Soulless](https://github.com/GeorgRottensteiner/Soulless) | PRG; D64 and T64 built around it | reaches the title screen; not played through, sound not checked |

The D64, T64 and P00 parsers have only been tried with files built for testing, not with images
found elsewhere.

## Accessibility

Toolbar buttons, the Save States window (headings and buttons that each name their slot), the
on-screen keyboard and the Firmware Manager have VoiceOver labels, and the short confirmations after
saves, loads and rewinds are announced. The window's subtitle gives the machine's state (running,
paused, speed). The emulated screen is a picture and cannot be read aloud; the display appears as an
image named "Commodore 64 display" whose value is the machine's state. This has been
checked in the accessibility tree, not with VoiceOver in use. The first-run firmware sheet has been
opened: each ROM's state is there as text, and Show ROM Folder in Finder opens Finder.

## Macs

Apple silicon only. macOS 14 is the deployment target; it has been used on macOS 27, and its tests run
on macOS 15 in CI. Version 0.7.0 and earlier crash on launch on macOS 15.

## Troubleshooting

| Problem | Try |
|---|---|
| "Cannot power on" | A firmware image is missing or the wrong size: see [ROMs](roms.md) |
| A game ignores the joystick | Most read port 2. **Settings > Input**: set port 2 to Keyboard or Game controller |
| The emulator stops when you switch apps | **Settings > Machine**: turn off Pause while in the background |
| Typing gives odd characters while firing | A real C64 does that too: joysticks share lines with the keyboard |
| Arrows and Space do not type | A port is set to Keyboard joystick; set it to something else |
| A game stops at "loading" | It loads more files from disk or tape, which is not supported yet |
| A machine-code program does nothing | Start it with `SYS` and the address the app reported |
| Wrong speed or a broken picture | Check the video standard in **Settings > Machine**: much software is PAL only |
| Finder opens another app | In Finder, **Get Info > Open with > Emu C64** |
| No sound | Check **Mute** and the volume; **Settings > Diagnostics** shows audio underruns |

When reporting a problem, give the file, where it came from, PAL or NTSC, the SID model and what you
saw.
