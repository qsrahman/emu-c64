# C API

Header: [`C64Core.h`](../Packages/C64Core/Sources/C64Core/include/C64Core.h). Swift uses
`import C64Core`.

| Function | Returns |
|---|---|
| `c64_core_api_version` | `C64_CORE_API_VERSION` of the built library |
| `c64_core_version_string` | Static string owned by the library |
| `c64_core_c_standard` | `__STDC_VERSION__` of the build |

These three are safe from any thread and allocate nothing.

## Machine

| Function | Notes |
|---|---|
| `c64_machine_create` / `_destroy` | Powered off, no firmware. `*out` is NULL on failure |
| `c64_machine_load_firmware` | Copies the bytes and SHA-256. Exact size; refused while on |
| `c64_machine_load_firmware` with `C64_FIRMWARE_DRIVE1541` | The 16 KiB 1541 ROM, which is optional |
| `c64_machine_set_drive_attached` | Connects a 1541 as device 8, with a powered-off machine and the drive ROM loaded. A state saved with a drive attaches one on load; one without detaches it |
| `c64_machine_get_drive_status` | Whether it is attached, its LED and motor lines, the drive CPU's PC and cycle count, whether a disk is in, write protected or modified, and the track under the head |
| `c64_machine_insert_disk` | Copies a D64 (35, or 40 to 42 tracks, with or without the error table, which is ignored) into the drive. The drive sees the change after a short sensor flicker, as a real one does. Needs a drive |
| `c64_machine_eject_disk` / `_set_disk_write_protected` | Takes the disk out; sets the write-protect switch (a protected disk is never written) |
| `c64_machine_disk_image_size` / `_read_disk_image` | The disk as a D64 with what the drive wrote, into a caller buffer. Does not change the machine |
| `c64_machine_commit_disk` | The host has saved the image: the disk counts as unmodified |
| `c64_disk_create_blank` | An empty, formatted 35-track D64 (name up to 16 characters, two-character ID) |
| `c64_machine_power_on` | Needs BASIC, KERNAL and character ROMs. Clears RAM and color RAM |
| `c64_machine_power_off` / `_reset` | Reset keeps memory |
| `c64_machine_run_cycles` | Exactly that many CPU cycles; no allocation |
| `c64_machine_get_snapshot` | Copies status into caller storage |
| `c64_machine_set_frame_exchange` | Borrowed; must outlive the machine |
| `c64_machine_set_palette` | Changes colors drawn, not emulation |
| `c64_machine_set_cycle_hook` | Optional observer of every cycle, for debuggers and traces. Runs on the owner's thread, must not call back into the machine |

## Input

| Function | Notes |
|---|---|
| `c64_machine_set_key` | A matrix position or `C64_KEY_RESTORE`. Held until released |
| `c64_machine_set_joystick` | Port 1 or 2, a set of `C64_JOY_*` bits |
| `c64_machine_type_text` | PETSCII into the KERNAL's buffer when it is empty; returns bytes taken |

A soft reset keeps held keys and switches; power on releases them.

## Programs

| Function | Notes |
|---|---|
| `c64_prg_inspect` | validates a PRG and says where it loads; no machine needed |
| `c64_machine_basic_ready` | BASIC is at its prompt, so a program can be loaded |
| `c64_machine_load_prg` | copies a PRG into RAM and, for BASIC, sets its pointers; see [media formats](media-formats.md) |

The image is borrowed for the call only.

## Disk images

A `C64Disk` is independent of any machine and owns a copy of the image. It never changes, so one
thread at a time may use it without other care.

| Function | |
|---|---|
| `c64_disk_open` | copies a D64 of 35, or 40 to 42 tracks; NULL on failure |
| `c64_disk_close` | frees it; NULL is allowed |
| `c64_disk_get_info` | name, ID, free blocks, number of files, damage |
| `c64_disk_get_entry` | one directory entry, deleted ones skipped |
| `c64_disk_read_file` | follows a file's chain into a caller buffer, or with NULL gives its size |

See [media formats](media-formats.md) for what is checked.

## T64 and P00

| Function | |
|---|---|
| `c64_p00_inspect` | checks a P00 header; the PRG follows it |
| `c64_t64_open` | copies a T64; NULL on failure |
| `c64_t64_close` | frees it; NULL is allowed |
| `c64_t64_get_info` | name and number of files |
| `c64_t64_get_entry` | one file's name, load address and length |
| `c64_t64_read_file` | writes a file as a PRG image, or with NULL gives its size |

## Paddles and the mouse

`c64_machine_set_paddles` sets what the SID reads from a control port's two POT lines;
`c64_machine_move_mouse` moves a 1351 in proportional mode, which reports its position modulo 64.
The SID sees the port that CIA 1's port A bits 7 and 6 select (01 is port 1, 10 is port 2); with
both or neither it reads 255. Buttons are joystick lines set with `c64_machine_set_joystick`: fire
and up for a mouse's left and right button, left and right for the first and second paddle's fire
button. None of this is saved in a state.

## Sound

| Function | Notes |
|---|---|
| `c64_machine_set_audio` | Ring and sample rate; borrowed. NULL or 0 stops output |
| `c64_machine_set_voice_mute` | Silences voices in the output only |
| `c64_audio_create` / `_destroy` | Capacity a power of two; destroy when both sides are done |
| `c64_audio_read` | Consumer. Real-time safe; pads with silence and counts an underrun |
| `c64_audio_flush` / `_write_silence` | Producer: drop stale samples, add a cushion |
| `c64_audio_available` / `_stats` | Either side |

One producer and one consumer. The write and read counts are published with release and read with
acquire ordering. A full ring drops new samples and counts an overrun.

## Video frames

| Function | Notes |
|---|---|
| `c64_frames_create` / `_destroy` | Three preallocated BGRA buffers; destroy when both sides are done |
| `c64_frames_acquire` | Consumer only. Leases the newest frame; false if none, or one is already leased |
| `c64_frames_release` | Consumer only. The frame's pixels are invalid afterwards |

One producer (the machine's owner) and one consumer may be on different threads. The producer never
waits: an untaken frame is overwritten. The hand-over is one atomic exchange with acquire-release
ordering. Frames are 416 pixels wide and 286 (PAL) or 248 (NTSC) high, and carry the rectangles of
the 320×200 window and the usual border.

A machine is not thread-safe: one owner makes every call. In the app that is the emulator thread.
Failures return a `C64Result` and fill the caller's `C64Error`, if given.

[`c64_types.h`](../Packages/C64Core/Sources/C64Core/include/c64_types.h) defines `C64Byte`,
`C64Word`, `C64Cycle`, `C64Result`, `C64Error` (caller-owned), `C64VideoStandard`, `C64SidModel`
and `C64MachineModel`.

## Save states

`c64_state_inspect` (any thread, no machine needed), `c64_machine_state_size`,
`c64_machine_save_state` and `c64_machine_load_state`. The caller supplies the output buffer and
any thumbnail bytes, and moves the files; the core touches none. A failed load changes nothing. See
[save-states.md](save-states.md) for the format and the result codes.

## Debugger

Owner-only, like the rest of the machine. `c64_machine_get_debug_state`, `_read_memory` and
`_disassemble` (which takes a `C64MemoryView`: the CPU's, or the RAM under the ROMs) return copies and have no side effects; `_write_memory` in the CPU's view is a CPU
write. `_set_breakpoint` marks addresses, `_set_watchpoint` marks them for reads or writes (`_get_watch_hit`
says what stopped), `_run_debug` is `_run_cycles` that returns early for either, `_run_frame` runs to
the end of a video frame,
`_step` runs one instruction, `_run_to` and `_begin_step_over` arrange for `_run_debug` to stop at an
address or after a
`JSR`, and `_begin_step_out` after the current routine returns. `_set_breakpoint_condition` limits a
breakpoint, `_set_event_breaks` adds stops on IRQ, NMI and a raster line, and `_set_registers` changes
A, X, Y, SP and the flags (an instruction under way is run to its end first). `_set_debug_capture` turns on the 4096-cycle trace ring (`_read_trace`) and the bus overlay;
both are preallocated in the machine and cost nothing while off. None of this is in a save state. See
[debugger.md](debugger.md).

## Internal components

The CPU (`m6502.h`), processor port, RAM, PLA, VIC-II, CIA, SID, `audio/ring.h`, `video/frames.h` and `machine/machine.h` headers are private to the core and
its tests. Their rules:

- Each `create` returns an object the caller frees with the matching `destroy`; NULL is allowed.
- The CPU (`m6502.h`, the standalone library) copies the `m6502_bus_t` it is given; the port copies the `C64Bus` it is given. Both borrow their context, which must outlive them.
- None is thread-safe. The machine gives them a single owner.
- Ticking and memory access cannot fail and never allocate.
