# Release checklist

What has to be true before a build is handed to other people, and where each item stands. Nothing
here is a claim of general compatibility: see [compatibility](compatibility.md).

## Packaging today

`scripts/build-app.sh` builds `build/app/Emu C64.app` and `build/EmuC64.dmg`: arm64 only, macOS 14 or
later, **ad hoc signed with the hardened runtime, not notarized**. Gatekeeper blocks it on another
Mac until the user tries to open it and then chooses Open Anyway under System Settings > Privacy &
Security (on macOS 14, right-click > Open also works), or until it is signed and notarized as below.

| Item | State |
|---|---|
| Sandbox | Off (`ENABLE_APP_SANDBOX = NO`). The app reads and writes `~/Library/Application Support/emu-c64/` and any file the user opens, so no security-scoped bookmarks are needed. Sandboxing would need them for ROM folders, recent files and media. |
| Hardened runtime | On |
| Entitlements | None. The app needs no JIT, no network and no unsigned libraries. Audio output needs no entitlement outside the sandbox. |
| Third-party code | cJSON (tests only, not shipped), Klaus Dormann and SingleStepTests data (tests only, downloaded, not committed). See [third-party notices](third-party-notices.md). |
| Bundled ROMs or games | None |

## Signing and notarizing (not done)

It needs an Apple Developer ID certificate, which this project does not have, so these steps have not
been run:

1. Build with a Developer ID Application identity in place of `CODE_SIGN_IDENTITY = "-"`, keeping
   the hardened runtime.
2. Check it: `codesign --verify --deep --strict --verbose=2 "Emu C64.app"`.
3. Submit the disk image: `xcrun notarytool submit EmuC64.dmg --keychain-profile PROFILE --wait`.
4. Staple the ticket: `xcrun stapler staple EmuC64.dmg`.
5. Check Gatekeeper's verdict: `spctl --assess --type open --context context:primary-signature -v EmuC64.dmg`.

## Checks

| Check | How | Last result |
|---|---|---|
| Core tests, all presets | `scripts/test-core.sh macos-debug`, `macos-release`, `macos-asan`, `macos-tsan` | pass (17 of 17 on all four presets, with ROMs, 2026-12-17; debug again at 0.7.6, 2026-12-18) |
| Format, analysis | `cmake --build --preset macos-debug --target format-check analyze cppcheck` | pass |
| CMake and SwiftPM agree | `scripts/validate-build-configs.sh` | pass |
| App tests | `xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -destination 'platform=macOS' test` | pass (150 tests at 0.7.6; 3 need the real ROMs and are skipped unless `TEST_RUNNER_EMU_C64_TEST_ROMS` names a ROM folder, and were run that way during the drive work; also clean under TSan, 2026-12-17) |
| State loader fuzzing | `C64_FUZZ_ITERATIONS=6000 build/macos-asan/tests/c64_core_tests` | clean (found and fixed a SID bug) |
| Soak | `c64_soak`, [development.md](development.md#soak-test) | see below |

### Soak results, 2026-12-15

These runs predate the debugger's changes to the core's cycle loop and have not been repeated.

All on the author's own firmware, two machines in lockstep with random input, states compared every
five emulated seconds, no difference found:

| Build | Model | Emulated time | Seed |
|---|---|---|---|
| debug | PAL | 120 s | 12345 |
| release | PAL | 1800 s | 1 |
| release | NTSC | 600 s | 2 |
| asan | PAL | 120 s | 7 |

This shows that the machine is deterministic, that a saved state restores it exactly and that nothing
the random input did crossed a memory error under asan. It does not show that software runs
correctly, and it is not a measurement of speed or of the app's audio and frames under load.

## Not done

- Developer ID signing and notarization (above).
- Speed, audio underruns and frame drops measured on named hardware: the app has run only on one
  Mac (macOS 27, Apple silicon); CI runs the tests on macOS 15 but measures nothing. Settings >
  Diagnostics shows the counters while it runs.
- A run on macOS 14, the deployment target.
- Hours-long soak runs and a soak run of the app itself, rather than the core.
- A compatibility matrix with more than the software listed in [compatibility](compatibility.md).
- Datasette and cartridges, which are later phases. The 1541 is byte-accurate, not bit-accurate:
  fast loaders and copy protection are not supported ([compatibility](compatibility.md)).
