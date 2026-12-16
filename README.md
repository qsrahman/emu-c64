# Emu C64

A Commodore 64 emulator for macOS: an ISO C17 core and a SwiftUI frontend. See [SPECS.md](SPECS.md)
and [PLAN.md](PLAN.md).

**Status: Phase 6 (timing).** With your own ROMs the machine boots to BASIC, shows it, takes keyboard
and joystick input and plays SID sound. Video and CPU timing are checked against
[VICE's test programs](docs/timing.md#test-programs) but are not cycle-accurate. It opens PRG
and P00 programs and lists D64 disk images and T64 archives; there is **no disk drive, tape or
cartridge support** yet (Phase 7, [media formats](docs/media-formats.md)).

## Requirements

- macOS 14 or later, on Apple silicon
- Xcode 16 or later (developed with Xcode 27.2). Recent versions need the Metal Toolchain component:
  `xcodebuild -downloadComponent MetalToolchain`
- CMake 3.21 or later, for the core alone
- cppcheck (optional, for the `cppcheck` target)

## Build and test

The C core:

```bash
scripts/test-core.sh macos-debug
```

Presets are `macos-debug`, `macos-release`, `macos-asan` and `macos-tsan`. All treat warnings as errors.

The app:

```bash
xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -destination 'platform=macOS' test
```

```bash
open macos/EmuC64.xcodeproj
```

Formatting, static analysis and the CMake/SwiftPM consistency check are described in
[docs/development.md](docs/development.md).

## Compatibility

[docs/compatibility.md](docs/compatibility.md) lists what runs, what does not and what to try.

## New to the code?

- [Debugger](docs/debugger.md), what it shows and how breakpoints and stepping behave.
- [Release notes](docs/release-notes.md), what the app does and its limitations.
- [Release checklist](docs/release.md), what is checked, how it was checked and what is still open.
- [Onboarding: C64Core](docs/onboarding-core.md), the emulator itself.
- [Onboarding: the EmuC64 app](docs/onboarding-app.md), the macOS app around it.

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

- No disk drive, tape or cartridge support. Programs load from PRG or P00 files or are picked out of
  a D64 or T64, so one that loads more files will not work.
- The SID is a digital approximation, the 6581 filter especially; see [docs/timing.md](docs/timing.md).
- The VIC-II and CIAs are not proven cycle-exact; see [docs/timing.md](docs/timing.md).
- Keyboard and joystick details are in [docs/input.md](docs/input.md).
- CPU limitations and validation are listed in [docs/cpu-6510.md](docs/cpu-6510.md).
- No ROM revision is recognized yet: every correctly sized image is used and labelled unrecognized.
- Apple silicon only. Intel Macs are not supported.

## License

MIT, see [LICENSE](LICENSE). Vendored code keeps its own license ([third_party/README.md](third_party/README.md)). Notices: [docs/third-party-notices.md](docs/third-party-notices.md).
