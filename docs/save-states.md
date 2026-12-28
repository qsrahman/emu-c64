# Save states

A save state holds everything the emulated machine is in the middle of, so it can be saved and
loaded at any cycle: mid-instruction, mid-line, mid-frame. Loading a state and running on gives
exactly the bytes, in RAM and in the chips, that the saved machine would have reached
(`tests/unit/test_state.c` checks this at every cycle of a stretch and at many other points).

## What is and is not in a state

In: CPU (registers and the position inside the current instruction or interrupt sequence), the 6510
port, RAM, color RAM, the VIC-II (counters, bad-line and sprite state, the pixels in flight), both
CIAs, the SID (voices, envelopes, filter and output filters), the master cycle count, the video
standard and SID model, and the SHA-256 fingerprints of the three ROMs. With a drive attached, the
optional `DRVE` section: the drive ROM's fingerprint, its CPU, RAM and both VIAs, the head
(half track, stepper offset, position in the track) and the disk with any tracks the drive has
written. The disk in a state is its own copy; it is not tied to the file it came from.

Not in: what the host owns or chooses. Keys and joystick switches, the palette, the audio sample
rate and muted voices, the frame buffers and the audio ring. After a load the host clears its audio
ring, and the first frame may be partly stale. Media in the Media window is not machine state.

## Container

All numbers are little-endian. The core writes every field one by one; no struct is copied.

| Header (24 bytes)  |                                                                  |
|--------------------|------------------------------------------------------------------|
| 8                  | `EMUC64ST`                                                       |
| u16, u16           | format version (1), reserved (0)                                 |
| u32, u32           | section count, total length of the file                          |
| u32                | CRC-32 of the first 20 bytes                                     |

Each section follows: `u32` four-character id, `u16` section version, `u16` flags (bit 0 =
required), `u32` payload length, `u32` CRC-32 of the payload, then the payload.

Sections: `PROF` (model, cycles, fingerprints), `CPU `, `PORT`, `RAM `, `CRAM`, `VIC `, `CIA1`,
`CIA2`, `SID `, and the optional `THMB`, a thumbnail the host supplies (a PNG; the core does not
look inside it), and `DRVE` (version 4), present when a drive was attached. Loading a state with
`DRVE` needs the drive ROM it was saved with (same fingerprint); one without `DRVE` detaches the drive. An unknown optional section is skipped; an unknown required one, or a section
version this build does not read, is refused. `CIA1` and `CIA2` are version 3 (2 added the serial
register's state, 3 the rest of the serial port's), `VIC ` is version 6 (2 added the light pen's and the sprite sequencers'
state, 3 the pending bottom border, 4 the collisions not yet in the registers, 5 the previous `$D011`, 6 the refresh counter), `PORT` is version 2 (which added
the levels held on the unconnected pins), `CPU ` is version 3, the layout of mos65xx's snapshot, `DRVE`
is version 5 (the drive's CPU in the same layout, the VIA timers' delays, the computer's last
serial lines and the drive's data bus), and `SID ` is version 3 (2 added the envelope's lag and the held waveform output, 3 the noise register's
shift and fade and the accumulator's delay); older
versions of the other sections are still read. A `CPU ` or `DRVE` section of an older version is
refused: it is from before the CPU library changed, no such states are kept, and nothing converts them.

## Loading

`c64_machine_load_state` is transactional: it checks the container, then that the machine model
and the three ROM fingerprints match, then parses every section into copies of the live
components and range-checks every field (a raster line past the last, a noise register wider than
23 bits, a CPU step that does not exist). Only when all of it is good does it commit. Any failure
leaves the machine exactly as it was. Results: `C64_RESULT_UNSUPPORTED_FORMAT` (not a state, or a
newer format), `C64_RESULT_CORRUPT_DATA` (damaged, truncated, impossible), `C64_RESULT_INCOMPATIBLE`
(another video standard, SID model or ROM), `C64_RESULT_MISSING_FIRMWARE`.

The SID's filter levels are stored as IEEE 754 floats (finite, within a limit); its coefficients are
not stored but recomputed from the registers on load, so no state can make the filter unstable. The sample position is exact; a state is exact
between builds that compute the SID the same way. Format version 1 is not promised to load into a
later core that changes the SID's arithmetic, which is what the section versions are for.

## The app

States live in `states/` of the data directory: `quick.c64state` and `slot-1` to `slot-8`. The
Save States window (File menu) shows each slot with its thumbnail, date, model and time, and marks
the current slot. Quick
Save and Quick Load are ⌥⌘S and ⌥⌘L. ⌥⌘] and ⌥⌘[ move the current slot on and back, and ⇧⌥⌘S and
⇧⌥⌘L save to and load from it, so slots can be used without the window.

Each slot's More menu exports its state to any file (`.c64state`) and imports one into it; a state
file dropped on a slot is imported too. Double-clicking a `.c64state` in Finder, or dropping it on
the main window, loads it at once. An imported file is checked as a container only; the chips'
checks happen when it is loaded, and a bad one is refused without disturbing the machine. A state carries its own machine model, so loading one into an
app set to the other standard builds the right machine; the Machine menu's model setting is left
alone. A load builds a new machine and swaps it in only after it succeeded, so a bad file leaves
the running machine running.

Rewind (⌥⌘Z) goes back two emulated seconds. The worker keeps one state a second in memory (about
70 KiB each), only while running at normal speed. Settings > Machine chooses how many seconds to keep:
off, 5, 10 (the default) or 30. Nothing is written to disk for it.
