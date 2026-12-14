# Emu C64

A Commodore 64 emulator for macOS: an ISO C17 core and a SwiftUI frontend. See [SPECS.md](SPECS.md)
and [PLAN.md](PLAN.md).

**Status: Phase 3 (video).** With your own ROMs the machine boots to BASIC `READY.` and the app shows
it, with a per-cycle VIC-II, sprites and all text and bitmap modes. There is **no keyboard yet**
(Phase 4), so you cannot type, and no sound (Phase 5).

## Requirements

- macOS 14 or later
- Xcode 16 or later (developed with Xcode 27.2). Recent versions need the Metal Toolchain component:
  `xcodebuild -downloadComponent MetalToolchain`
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

- No keyboard, joystick, sound or media.
- The VIC-II is not proven cycle-exact and the CIAs are placeholders; see [docs/timing.md](docs/timing.md).
- CPU limitations and validation are listed in [docs/cpu-6510.md](docs/cpu-6510.md).
- No ROM revision is recognized yet: every correctly sized image is used and labelled unrecognized.
- Built and tested on Apple silicon. `x86_64` has been compiled but never run.

## License

MIT, see [LICENSE](LICENSE). Vendored code keeps its own license ([third_party/README.md](third_party/README.md)).
