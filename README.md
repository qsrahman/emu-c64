# Emu C64

A Commodore 64 emulator for macOS: an ISO C17 core and a SwiftUI frontend. See [SPECS.md](SPECS.md)
and [PLAN.md](PLAN.md).

**Status: Phase 2 (BASIC boot).** With your own ROMs the machine boots to BASIC `READY.` for PAL and
NTSC. The app loads firmware and runs the machine, but there is **no picture or keyboard yet**
(Phases 3 and 4), so you cannot see or type at BASIC in the app.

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
| `third_party/` | Vendored Unity and cJSON (tests only) |

## Known limitations

- No video output, keyboard, joystick, sound or media.
- The VIC-II and CIA are placeholders; see [docs/timing.md](docs/timing.md).
- CPU limitations and validation are listed in [docs/cpu-6510.md](docs/cpu-6510.md).
- No ROM revision is recognized yet: every correctly sized image is used and labelled unrecognized.
- Built and tested on Apple silicon. `x86_64` has been compiled but never run.

## License

MIT, see [LICENSE](LICENSE). Vendored code keeps its own license ([third_party/README.md](third_party/README.md)).
