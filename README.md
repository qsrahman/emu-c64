# Emu C64

A Commodore 64 emulator for macOS: an ISO C17 core and a SwiftUI frontend. See [SPECS.md](SPECS.md)
and [PLAN.md](PLAN.md).

**Status: Phase 0 (foundation).** The app opens a window with a cleared Metal view and prepares its
data directory. There is no C64 hardware yet: nothing boots, runs or plays.

## Requirements

- macOS 14 or later
- Xcode 16 or later (developed with Xcode 27.2)
- CMake 3.21 or later, for the core alone
- cppcheck (optional, for the `cppcheck` target)

## Build and test

The C core:

```bash
scripts/test-core.sh macos-debug
```

Presets are `macos-debug`, `macos-release` and `macos-asan`. All treat warnings as errors.

The app:

```bash
xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -destination 'platform=macOS' test
```

```bash
open macos/EmuC64.xcodeproj
```

Formatting, static analysis and the CMake/SwiftPM consistency check are described in
[docs/development.md](docs/development.md).

## Data and ROMs

No firmware is included or downloaded. The app creates `~/Library/Application Support/emu-c64/`;
`EMU_C64_HOME` (an absolute path) overrides it. See [docs/roms.md](docs/roms.md).

## Layout

| Path | Contents |
|---|---|
| `Packages/C64Core/` | The C core, built by both SwiftPM and CMake |
| `macos/` | The SwiftUI app and its XCTests |
| `tests/` | Unity tests for the core |
| `third_party/` | Vendored Unity (tests only) |

## Known limitations

- No machine: no CPU, memory, video, audio, input or media.
- ROM files are not read or validated, and there is no Firmware Manager (Phase 2).
- Only `schema_version` and `paths` are read from `config.json`.
- Built and tested on Apple silicon. `x86_64` has been compiled but never run.
- No license has been chosen for the project yet.
