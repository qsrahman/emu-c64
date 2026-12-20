# Development

## Phase 0 decisions (SPECS.md section 31)

| Decision | Choice |
|---|---|
| Deployment target | macOS 14.0 |
| Architectures | `arm64` only (decided 2026-12-14; Intel dropped) |
| Toolchain | Xcode 27.2, Apple clang 21, Swift 6.4 (language mode 6) |
| Distribution | Direct, **not sandboxed**, hardened runtime, no entitlements. Signed to run locally; Developer ID and notarization are Phase 10 ([release.md](release.md)). |
| Machine profile | PAL, VIC-II 6569, SID 6581 |
| Renderer pixel format | BGRA8 only |
| Source manifest | Every `.c` under `Packages/C64Core/Sources/C64Core`, for both builds |
| Audio (Phase 5) | `AVAudioSourceNode` |
| Keyboard (Phase 4) | Symbolic mapping by default, positional as an option, US ANSI layout first. Revised 2026-12-14 from positional only. |
| Emulator worker (Phase 2) | A dedicated `Thread` |

## Versions and builds

| Number | Where | When it changes |
|---|---|---|
| Version `0.X.Y` | `C64_CORE_VERSION` in `C64Core.h` and the app's `MARKETING_VERSION` | `X` is the latest completed phase; `Y` goes up for each further build handed out |
| `1.0.0` | the same | when Phase 10's release gate is met |
| Build number | passed to `xcodebuild` | the commit count; never edited |
| `C64_CORE_API_VERSION` | `C64Core.h` | on every incompatible change to that header |

Build the app to hand out with:

```bash
scripts/build-app.sh
```

It writes `build/app/Emu C64.app` and `build/EmuC64.dmg`. Build from a clean tree, then tag that
commit `vX.Y.Z`. Builds made from Xcode show build number 1 and are for development only. The build
number is meaningful on `main`: two branches can reach the same count.

## Adding a C source file

Put it under `Packages/C64Core/Sources/C64Core/<module>/`. Both builds pick it up. Public headers
go in `include/` and are included from `C64Core.h`; private headers stay in their module and are
included as `"module/name.h"`. Then run:

```bash
scripts/validate-build-configs.sh
```

It asks SwiftPM and CMake what they build, and fails if the C standard, defines, include paths or
source set differ. `core/version.c` also fails to compile unless the core is built as strict C17.

Swift files need no project edits: `macos/EmuC64` and `macos/EmuC64Tests` are folder references.

## Checks

```bash
cmake --preset macos-debug
```

```bash
cmake --build --preset macos-debug --target format-check analyze cppcheck
```

`format` rewrites C files in place. The `core_boundary` test rejects, in the core, headers outside
ISO C, filesystem and environment calls, other languages, and one component including another. A
module that combines components must be listed in `may_combine` in `tests/check_core_boundary.cmake`.

## Fuzzing

`test_mutated_states_are_refused_or_run_safely` damages sections of a save state, repairs the
checksums so the damage reaches the chips' range checks, and loads the result. Whatever is accepted
runs for 20,000 cycles and must save to a state that loads again. It runs 600 rounds in every test
run; for a long hunt under the sanitizer:

```bash
C64_FUZZ_ITERATIONS=20000 build/macos-asan/tests/c64_core_tests
```

The D64 and T64 parsers have randomized damage tests of their own (`test_random_damage`,
`test_random_t64_damage`), and `test_random_prg_and_p00_images_never_reach_outside_memory` feeds random
images to the PRG and P00 checks and the PRG loader.

## Soak test

`c64_soak` runs two machines on your own firmware for a long time, giving both the same random keys,
joystick, paddle, mouse, reset and typing input, and compares them every five emulated seconds:
their saved states must be byte for byte equal, and a state loaded back must save to the same bytes
again. It also checks that the machine never reports an error and that frames are whole. A failure
prints the seed and the slice, so the run can be repeated.

```bash
cmake --build --preset macos-release --target c64_soak
build/macos-release/tests/c64_soak ~/Library/Application\ Support/emu-c64/roms --seconds 600 --seed 2
```

`--ntsc` and `--seed N` change the model and the input. With `C64_ROM_DIR` set, a 30 second run is
part of `ctest` as `soak_short`. A release build runs about five times faster than real time, an asan
build about a quarter as fast as real time.

Both machines have an audio ring and a frame exchange because the SID's output stage and the VIC's
row being drawn are only advanced with them attached, and they are part of a saved state.

## Thread Sanitizer

It checks the handoff of frames and samples between threads. Run the core tests with the preset:

```bash
scripts/test-core.sh macos-tsan
```

and the app tests, stopping at the first race:

```bash
TEST_RUNNER_TSAN_OPTIONS=halt_on_error=1 xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -destination 'platform=macOS' -enableThreadSanitizer YES test
```

The instrumented core is several times slower, so a test must not expect a speed.

## Tests and your data

The scheme's test action sets `EMU_C64_HOME` to a folder in the build products, because the app
under test prepares a data directory on launch.

## Booting real firmware

The `boot_basic` test boots your own ROMs to BASIC, types one command into the keyboard buffer and
another on the emulated key matrix, then warm-starts with RUN/STOP+RESTORE, for PAL and NTSC. It is skipped unless you point it at a ROM directory, and CI
cannot run it:

```bash
cmake --preset macos-debug -DC64_ROM_DIR="$HOME/Library/Application Support/emu-c64/roms"
```

## The headless frame runner

`c64_frame` boots your ROMs, optionally loads and runs a PRG, and captures the picture:

```bash
./build/macos-release/tests/c64_frame "$HOME/Library/Application Support/emu-c64/roms" --prg demo.prg --cycles 8000000 --bmp frame.bmp
```

It prints a hash of the bordered picture; `--expect HASH` makes it fail on a difference, and
`--ntsc` selects the other machine. `--wav FILE` records the sound from when the program starts. Screens captured from real ROMs are not committed. The committed
regression fixture is `test_composed_frame_is_unchanged`, which uses synthetic ROMs.

## The 1541 drive

Without ROMs checked in, the drive is tested two ways. The unit tests (`test_drive.c`, `test_via.c`)
give the drive a few bytes of hand-written 6502 code as ROM and check the CPU, the clock, the
interrupts and each bus line in both directions. With `C64_ROM_DIR` set, and the 1541 ROM at
`drive1541/1541.rom` in it, `drive_dos_answers` runs the drive's real DOS: a BASIC program opens the
command channel and prints its status, which must be the power-on message `73,CBM DOS V2.6 1541`.
`no_drive_is_not_present` checks that without a drive the same bus gives `?DEVICE NOT PRESENT`.

The disk is tested the same way. `test_gcr.c` encodes every track, decodes it again and checks that
a D64 survives the round trip byte for byte. With ROMs, `drive_dos_lists_a_blank_disk`,
`drive_dos_saves_and_reads_back`, `drive_dos_refuses_to_write_a_protected_disk` and
`drive_state_resumes_a_save` (a state saved in the middle of `SAVE`, loaded, and the save finishes)
run the real DOS against blank disks. `c64_play ROMS - --drive --disk GAME.d64` mounts a disk and
writes the drive's changes back to the file; `--blank` starts with an empty disk, `--protect`
write-protects it, and the steps `insert=D64`, `eject=1`, `savestate=FILE` and `loadstate=FILE`
change disks and save states while it runs. `c64_soak ROMS --drive` adds typed `LOAD`, `SAVE` and
`SCRATCH`, and disk changes, to the soak's random input.

## Timing test programs

`c64_play ROMS - --drive ...` runs the machine as it boots, with a 1541 (`-` for no program); its
steps `type=TEXT` (with `|` for Return) and `text=1` (print the screen) are for trying BASIC and DOS
commands without a picture. `c64_play` tries a program with scripted input and captures the picture, or the sound as a WAV file, at
chosen points. It takes a
PRG or P00, or a D64 or T64 whose first program it uses:

```bash
./build/macos-release/tests/c64_play "$HOME/Library/Application Support/emu-c64/roms" game.d64 wait=500 joy2=16 wait=10 joy2=0 wait=100 bmp=frame.bmp
```

The steps are described at the top of [`play.c`](../tests/external/play.c). The programs tried with it
are listed in [compatibility](compatibility.md#software-tried).

`c64_testbench` runs one program of the VICE test suite, and `testbench.py` runs all that apply and
prints a count for each group ([timing.md](timing.md#test-programs)). It needs your ROMs and a
checkout of the suite, which is not downloaded for you:

```bash
git clone --depth 1 https://github.com/libsidplayfp/VICE-testprogs build/testprogs
```

```bash
python3 tests/external/testbench.py build/macos-release/tests/c64_testbench "$HOME/Library/Application Support/emu-c64/roms" build/testprogs --out results.tsv
```

`--only REGEX` limits the run. A full one takes about ten minutes, most of it the 1541 test suite.

## External CPU suites

See [cpu-6510.md](cpu-6510.md). Configure never downloads; the fetch scripts do.
