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
| Core tests, all presets | `scripts/test-core.sh macos-debug`, `macos-release`, `macos-asan`, `macos-tsan` | pass (with ROMs: 18 of 18 on debug and release, 2026-12-25; 17 of 17 on asan, 2026-12-22, before the SID and VIC-II changes; tsan last on 2026-12-17) |
| Format, analysis | `cmake --build --preset macos-debug --target format-check analyze cppcheck` | pass |
| CMake and SwiftPM agree | `scripts/validate-build-configs.sh` | pass |
| App tests | `xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -destination 'platform=macOS' test` | pass (163 tests, 2026-12-25; 3 need the real ROMs and are skipped unless `TEST_RUNNER_EMU_C64_TEST_ROMS` names a ROM folder, and were run that way during the drive work; also clean under TSan, 2026-12-17) |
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

### App speed, audio and frames, 2026-12-21

Release build 0.7.10 (106) of the app, on a MacBook Pro (Mac16,7, Apple M4 Pro, 24 GB) with macOS
27.3 and its built-in Liquid Retina XDR display, the window in front, running BASIC at its prompt,
volume low. Read from Settings > Diagnostics and the status bar; each run was left alone. This
shows the app's pacing, sound and picture on one Mac. It does not show how a game with a busy
VIC-II or SID behaves, and the same cost applies to any program, since every chip runs every cycle.

| Run | Emulated | Speed | Fell behind | Audio underruns | Pictures put off | Frames shown | Frames skipped |
|---|---|---|---|---|---|---|---|
| PAL, 100% | 103 s | 102% | 0 | 44, none after the start | 0 | 5,167 | 21 (0.4%) |
| NTSC, 100% | 68 s | 100% | 0 | 279, none after the start | 0 | 3,821 | 225 (5.6%) |
| PAL, 200% | 78 s | 201% | 0 | 278 in all | 0 | 4,677 | 3,147 |
| NTSC, 100%, drawn at the display's rate | 70 s | 100% | 0 | 307, none after the start | 0 | 4,208 | 7 (0.2%) |
| NTSC, 100%, drawn 60 times a second (a build that forced it, on the same Mac) | 85 s | 100% | 0 | 833, none after the start | 0 | 4,627 | 299 (6.1%) |

- **Speed and pacing:** the machine kept its pace in every run, and the worker never had to drop
  time. A Debug build cannot hold 200%; Release does.
- **Audio underruns:** a burst of 44 to 279 reads padded with silence comes within a few seconds
  of starting the app, before the machine is powered on, and then the count stays still, powered
  on or off. None came while the machine ran, and no samples were dropped (overruns 0).
- **Frames (before the display-rate change below):** PAL at 100% skips almost none. NTSC at 100% skips about one frame in eighteen. The
  machine publishes 59.94 frames a second and the picture is drawn at 60, so the two are nearly
  in step and any jitter in when a frame is published makes the next draw miss one. At 200% about
  40% are skipped, as the machine publishes 100 a second; that is not a loss. A run with the window
  behind others had 6% skipped. The picture is now drawn as often as the display refreshes (120
  times a second here), and the NTSC run skipped 0.2%. A 60 Hz display cannot be drawn faster. A
  build that forced 60 draws a second on this Mac's display skipped 6.1% of NTSC frames. A queue of
  two frames (unreleased) fixed that: in a run of 6,000 draws (100 s) at a forced 60, the same
  conditions with and without it, the old code skipped 315 frames and showed 335 draws twice, and
  the queue skipped none and showed 19 twice. A real 60 Hz display was not tried. The queue's cost, in
  the same runs (a forced 60, 60 s each): CPU time was the same, 25.1 s for both, about 41% of a core
  with the machine at the BASIC prompt; memory was 6 MB higher (119 against 113 MB); and 11% of draws
  (440 of 3,900) showed a frame while a newer one waited, which is up to one frame (16.7 ms) of
  delay, 1.9 ms on average. With the window minimized the run took 39% of a core, the same as visible: the machine keeps
  running, and that is the cost. A variant that stopped the pull timer while no draws came made no
  difference, so it was dropped.
- Not measured: a real 60 Hz or external display, other Macs, macOS 14, long runs, a game loading from
  disk or playing, and the sound heard by ear.

## Not done

- Developer ID signing and notarization (above).
- Speed, audio underruns and frame drops measured on more than one Mac, and under load (above):
  the app has run only on one Mac (macOS 27, Apple silicon); CI runs the tests on macOS 15 but
  measures nothing.
- A run on macOS 14, the deployment target.
- Hours-long soak runs and a soak run of the app itself, rather than the core.
- A compatibility matrix with more than the software listed in [compatibility](compatibility.md).
- Datasette and cartridges, which are later phases. The 1541 is byte-accurate, not bit-accurate:
  fast loaders and copy protection are not supported ([compatibility](compatibility.md)).
