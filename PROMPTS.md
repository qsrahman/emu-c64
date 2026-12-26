# Emu C64 — Claude Code Implementation Prompts

This document contains executable, phase-by-phase prompts for implementing the project defined in `SPECS.md`. The application is a native macOS SwiftUI frontend backed by a portable ISO C17 Commodore 64 emulation core.

**Read first:** `AGENTS.md` (persistent coding-agent rules), `SPECS.md` (authoritative requirements), and `PLAN.md` (phase order and milestones).

## How to use this document

1. Put `AGENTS.md`, `SPECS.md`, `PROMPTS.md`, and `PLAN.md` in the repository root.
2. Start a Claude Code session at the repository root and ask it to read all four documents.
3. Execute only one phase prompt at a time. Do not paste all phases as one task.
4. Require the completion report and acceptance audit at the end of each phase.
5. Review the diff, run the documented commands, and commit a completed phase before starting the next one.
6. If resuming work, ask Claude Code to inspect the repository and phase report rather than trusting chat history.

### Fixed architecture

- C17: all emulated hardware, timing, media parsing, and state serialization.
- Swift + SwiftUI: native macOS app and UI.
- Metal + MetalKit: VIC-II framebuffer presentation.
- AVFoundation/AVAudioEngine: SID PCM output.
- AppKit: keyboard event capture and native macOS integration.
- GameController: gamepad input.
- CMake + Unity: independent C17 build and tests.
- Xcode + local Swift package `Packages/C64Core`: macOS application integration.

No C++, Objective-C++, `.mm`, raylib, raygui, SDL, Dear ImGui, or rlImGui. The one exception is C++ in the wxWidgets frontend under `frontends/wx/` (`SPECS.md` §33).

---

# 1. Persistent repository instructions

Use this as the initial instruction for a new Claude Code session:

```text
You are the senior systems engineer implementing Emu C64.

Before editing, read AGENTS.md, SPECS.md, PLAN.md, and PROMPTS.md. AGENTS.md defines the persistent coding rules. SPECS.md is the authoritative technical/product specification. PLAN.md defines phase dependencies and deliverables. PROMPTS.md contains the phase prompt being executed.

The architecture is fixed:
- ISO C17 for all C64 emulation and hardware implementation.
- Swift + SwiftUI for the native macOS frontend.
- Metal + MetalKit for framebuffer presentation.
- AVFoundation/AVAudioEngine for audio output.
- AppKit for keyboard input.
- GameController for physical controllers.
- CMake + Unity for the independent C core build/tests.
- Xcode + local Swift package Packages/C64Core to expose the C API to Swift.

Do not use C++ (except under frontends/wx/, SPECS.md §33), Objective-C++, .mm, raylib, raygui, SDL, Dear ImGui, or rlImGui. Do not put C64 hardware behavior in Swift or Apple framework dependencies in C. The C core must not perform filesystem access; the Swift app reads bytes and passes them to C APIs. Do not bundle/download/create placeholder ROMs.

Work only on the phase explicitly requested. First inspect git status, repository structure, existing implementation, build presets, and tests. Preserve user changes. State a concise plan, implement incrementally, add tests with each behavior, run focused and full relevant tests, and update documentation. Do not fabricate build/test results or claim compatibility without evidence.

At completion, report implemented work, files changed, design decisions, exact commands/results, tests, API/ownership/threading changes, limitations, a requirement checklist, and readiness for the next phase. Do not start the next phase without being asked.
```

---

# 2. Phase 0 — Repository, C17 core package, and native macOS shell ✅ Done

**Goal:** Establish the repository, strict C17 core build and tests, a SwiftUI macOS app, the Swift/C integration path, and application data/ROM directory services. Do not implement C64 hardware yet.

```text
Implement Phase 0 — Repository, C17 core package, and native macOS shell — from SPECS.md and PLAN.md.

Start by reading AGENTS.md, SPECS.md, PLAN.md, and this prompt. Inspect the full repository, git status, available Xcode/CMake/Swift toolchains, and existing project files. Preserve user changes. Do not implement CPU, memory banking, VIC-II, SID, CIA, media emulation, or drive behavior in this phase.

DESIGN AND BUILD SETUP
1. Establish the repository layout from Section 24 of SPECS.md.
2. Create a C-only top-level CMake project (`project(... LANGUAGES C)`) requiring CMake 3.21+ and strict C17 (`C_STANDARD 17`, required, extensions off) on every first-party C target.
3. Create `c64_core` as a static C library and `c64_core_tests` using Unity. Initially the library may contain a minimal versioned public C API and no-op/testable scaffolding, but do not add fake hardware behavior.
4. Create `Packages/C64Core/Package.swift` with a C target exposing the same public header/module as the CMake-built core. Configure the target for C17. The Xcode app must consume this local package as a local package dependency.
5. Keep the CMake and SwiftPM source sets synchronized. Prefer a single C source directory and a small verification script/test that compares CMake/SwiftPM target inclusion. Document how a new C source is added and verified.
6. Add Debug/Release CMake presets, compiler warnings, clang-format configuration, and optional Clang Static Analyzer/cppcheck configuration. Add AddressSanitizer/UndefinedBehaviorSanitizer presets where supported.
7. Pin Unity to a tag/commit. Do not add a C++ dependency or runtime library.

NATIVE APP SHELL
8. Create `macos/EmuC64.xcodeproj` and a SwiftUI macOS app target named/schemed `EmuC64` (or record the actual selected name consistently).
9. Import the local `C64Core` Swift package from the app target and prove Swift can call a harmless C API function. Use the public C module; do not add an Objective-C or C++ wrapper.
10. Create the minimum app structure: `EmuC64App`, `AppModel`, `EmulatorController` placeholder, `MainWindowView`, and a display container. The app should open a native resizable window with native SwiftUI menus/commands and a clearly labelled placeholder display. Do not build a fake C64 screen or emulate hardware.
11. Create the Metal display integration shell: an `NSViewRepresentable` host for `MTKView`, a renderer object, and a basic clear/present path. Do not connect a framebuffer yet.
12. Keep AppKit/Metal/SwiftUI imports entirely in `macos/` Swift source. Keep Apple frameworks out of CMake's C core target.

APPLICATION DATA AND ROM PATHS
13. Resolve the macOS Application Support location using Foundation's directory APIs. Default root: `~/Library/Application Support/emu-c64/`.
14. Support `EMU_C64_HOME` only when it is a non-empty absolute usable path. If invalid or relative, report a diagnostic and fall back to the Foundation Application Support default. Make path resolution injectable for unit tests. Decide and document whether the app is sandboxed; do not claim an absolute override is usable from a sandbox unless the selected security-scoped access/container policy permits it.
15. Create, idempotently: `roms/c64/`, `roms/drive1541/`, `media/`, `states/`, `screenshots/`, and `logs/`. Do not create ROM files.
16. Add the default ROM path model and initial versioned Codable configuration. `paths.rom_directory` defaults to `roms`; relative root paths resolve against the app data directory, never the current working directory. Add per-ROM path fields but do not load firmware in this phase.
17. Add `docs/roms.md` with the exact macOS path, expected firmware filenames/sizes, EMU_C64_HOME semantics, and legal acquisition warning. Add a concise ROM setup note in the created user `roms` directory, not in the repository runtime path.
18. Add tests for default path resolution, override validation, relative/absolute ROM-root resolution, directory creation, idempotency, spaces, missing environment values, and invalid EMU_C64_HOME.

TESTING AND DOCUMENTATION
19. Add XCTest targets for path/config services and the Swift/C import smoke test.
20. Add C Unity smoke tests and prove `c64_core` compiles without Apple framework dependencies.
21. Decide and record the initial distribution/sandbox policy, entitlements, and effective Application Support location. If sandboxed, test container paths and reject inaccessible `EMU_C64_HOME` overrides with a useful message.
22. Add README.md with exact verified configure/build/test/open commands, required Xcode/CMake versions, project layout, ROM paths, distribution/sandbox behavior, and known limitations.
23. Add CI for CMake/Unity and Xcode/XCTest on available macOS runners. The app targets Apple Silicon only.

CONSTRAINTS
- No C++/Objective-C++/`.mm` source.
- No raylib/raygui/SDL/ImGui dependencies.
- No C64 hardware implementation in this phase.
- No ROM files, placeholder ROMs, firmware downloads, or proprietary test binaries.
- No Apple framework imports or links in `c64_core`.
- Do not introduce unnecessary Swift package dependencies.

VALIDATION
- Configure/build Debug and Release C core.
- Run Unity tests and sanitizers where available.
- Build and run the macOS app from Xcode.
- Run XCTest.
- Verify Swift imports and calls the C API.
- Verify C17 is enforced in both CMake and the Swift package target.
- Verify C core has no Apple framework dependency.
- Verify source manifests/configuration cannot silently drift.
- Verify data directories and ROM path resolution with injected test paths.
- Run formatting and configured static analysis.

Do not proceed to Phase 1. Finish with the required completion report and phase acceptance checklist.
```

**Phase 0 gate:** Strict C17 core builds/tests independently; the SwiftUI app launches and imports the C API; Metal view shell opens; app-data/ROM paths are correct; no hardware behavior is claimed.

---

# 3. Phase 1 — Core types, bus, memory, and 6510 CPU ✅ Done

**Goal:** Implement a thoroughly tested 6510 CPU and the minimum C memory/bus foundation. Full PLA and firmware boot are Phase 2.

```text
Implement Phase 1 — Core types, bus, memory, and 6510 CPU — from SPECS.md and PLAN.md.

Inspect the Phase 0 code and completion report. Reuse the established C17 targets, API naming, ownership, error conventions, and Unity tests. Do not implement VIC-II, SID, CIA, full PLA behavior, ROM settings UI, or BASIC boot.

DESIGN
1. Define fixed-width core types, result/error types, machine configuration foundations, CPU state, bus access source, and memory contracts.
2. Keep public interfaces opaque where appropriate and document ownership, buffer lifetimes, and thread-safety.
3. Decide how instruction execution and bus accesses are represented so Phase 6 can move to bus-cycle/micro-operation execution without replacing the full CPU interface. Avoid an instruction-at-once design that makes later arbitration impossible.
4. Implement the 6510 processor port at $0000/$0001, including DDR and pin behavior required by later PLA mapping.

IMPLEMENT
5. Implement 64 KiB RAM and a simple test bus with explicit read/write source context.
6. Implement A, X, Y, PC, SP, and status flags.
7. Implement every official NMOS 6502/6510 opcode and addressing mode.
8. Implement flag behavior, decimal arithmetic, stack behavior, reset, IRQ, NMI, branches, page-cross penalties, and documented bus sequences to the current execution accuracy level.
9. Define deterministic behavior for every opcode byte. Add common undocumented opcodes only when supported by known behavior/tests; document unstable/unimplemented cases.
10. Add CPU state inspection, minimal disassembly, and instruction/bus trace foundations.
11. Keep hot-path memory preallocated. Do not introduce heap allocation per instruction or cycle.

TESTING
- Test all official opcodes/addressing modes, including representative operand combinations.
- Test flags, decimal mode, branches, page crossings, stack, reset, IRQ/NMI, and processor port.
- Test read/write bus behavior and memory boundaries.
- Integrate external 6502 suites only after verifying provenance, license, and ROM availability. Do not fabricate a pass.
- Add deterministic trace tests.
- Run C sanitizers where supported.

CONSTRAINTS
- C17 only in emulator core. No Swift hardware logic.
- No Apple frameworks or filesystem APIs in core.
- Do not serialize raw C struct memory.
- Preserve a path to bus-cycle CPU execution for Phase 6.

Run focused CPU tests, full current C tests, and static analysis. Do not start Phase 2. Finish with the required completion report and explicit CPU limitations.
```

**Phase 1 gate:** All official CPU instructions/addressing modes are implemented and tested to the documented level; processor port works; tests run independently of the app.

---

# 4. Phase 2 — PLA, ROM management, machine reset, and BASIC boot ✅ Done

**Goal:** Assemble a bootable C64 machine using firmware selected by the user through the native SwiftUI application.

```text
Implement Phase 2 — PLA, ROM management, machine reset, and BASIC boot — from SPECS.md and PLAN.md.

Inspect Phase 1 and resolve any CPU/memory contract gaps. Do not start VIC-II graphics, SID, full CIA, media emulation, or 1541 work.

ROM PATH CONTRACT
1. Use the Swift path service from Phase 0. Default macOS data root is the Foundation Application Support directory ending in `emu-c64/`; valid absolute EMU_C64_HOME overrides it.
2. Default ROM root is `<application-data-directory>/roms/`.
3. Default files:
   - `roms/c64/basic.rom` — exactly 8 KiB.
   - `roms/c64/kernal.rom` — exactly 8 KiB.
   - `roms/c64/chargen.rom` — exactly 4 KiB.
   - `roms/drive1541/1541.rom` — required only for full drive CPU/firmware emulation; size must match the selected drive firmware profile.
4. `paths.rom_directory` defaults to `roms`. Relative ROM-root paths resolve against the app data directory, never the process working directory.
5. Per-ROM overrides (`basic_rom`, `kernal_rom`, `chargen_rom`, `drive1541_rom`) are optional. Relative overrides resolve against the resolved ROM root; absolute overrides are used as supplied.
6. Never search the bundle, executable directory, current working directory, or whole filesystem implicitly. Never download/create/modify ROM files.
7. Swift loads files as `Data`, validates role-specific size, computes SHA-256 using CryptoKit, and passes bytes plus fingerprint to C. C copies the data; it must not retain Swift's temporary pointer.
8. Firmware Manager must display role, path, expected/actual size, SHA-256, recognized revision if known, and valid/missing/invalid/unrecognized status. Correctly sized unknown fingerprints may be accepted as unrecognized; do not invent revision identification.

IMPLEMENT
9. Define C64 machine configuration and data-driven PAL/NTSC/machine profile constants.
10. Implement the PLA-controlled CPU memory mapping using 6510 processor-port signals and cartridge-line inputs.
11. Implement RAM, color RAM, BASIC/KERNAL/character ROM visibility, and I/O decode framework.
12. Implement CPU and VIC-II memory-view separation (VIC access can initially be a stubbed internal interface until Phase 3).
13. Implement firmware-load C API accepting role, byte pointer/length, and 32-byte SHA-256. Validate lengths in C as a second defensive layer and copy into emulator-owned memory.
14. Implement machine creation, power-on, reset, power-off, reset-vector behavior, and processor-port initial state.
15. Add FirmwareManagerView with ROM root selection, per-ROM file selection, status/error details, and persisted configuration.
16. App must launch without firmware. Boot must fail with actionable role/path diagnostics if required ROMs are unavailable. ROM manager and other non-ROM-dependent features remain usable.
17. Add/update `docs/roms.md` and README with exact macOS locations and setup guidance.

TESTING
- Unit-test PLA banking combinations, ROM overlays, I/O/character-ROM/RAM selection, processor port, color RAM basics, and bus decode.
- Test missing/wrong-size/valid/unknown-fingerprint ROMs with synthetic test data.
- Test custom ROM root and per-file absolute/relative overrides.
- Test that C copies firmware bytes and does not retain caller memory.
- Verify app starts without ROMs and displays actionable setup guidance.
- Do not use proprietary ROM binaries in CI unless redistribution is authorized.

Do not proceed to Phase 3. Finish with the required completion report and machine boot gate results. If user-owned ROMs are unavailable, report that end-to-end boot could not be tested rather than inventing a result.
```

**Phase 2 gate:** Synthetic unit tests pass; app ROM manager works; with lawful user-supplied ROMs the machine reaches BASIC READY; missing firmware does not prevent app launch.

---

# 5. Phase 3 — VIC-II functional video and Metal presentation ✅ Done

**Goal:** Implement functional video generation in C and present the resulting frames through SwiftUI/MetalKit.

```text
Implement Phase 3 — VIC-II functional video and Metal presentation — from SPECS.md and PLAN.md.

Inspect the current C machine/memory contracts and Swift display shell. Keep VIC-II behavior in C. Metal is a presentation layer only. Build the VIC-II on a per-cycle sequencer with badline and sprite stalls; proving cycle accuracy belongs to Phase 6.

C CORE
1. Implement VIC-II register storage, readable/writable masks, mirrors, raster counters, frame/line tracking, and interrupts, all driven by a per-cycle table for each chip model. Add the CPU's RDY input and per-source IRQ and NMI lines, and return the VIC-II's last first-half fetch on open bus.
2. Implement standard text, multicolor text, high-resolution bitmap, multicolor bitmap, and extended-color text modes.
3. Implement border/background colors, scrolling, character/screen fetches, and all eight sprites including positioning, expansion, multicolor, priority, and collisions.
4. Implement VIC-II-specific memory access and 16 KiB bank selection through CIA 2 interface hooks.
5. Produce a documented RGBA8 or BGRA8 framebuffer with width, height, stride, visible area, sequence number, and selected palette.
6. Implement bounded frame publication with leases. The producer must never wait for the Metal renderer. Define ownership and release semantics precisely; if all frame slots are held, drop a presentation frame only.
7. Add deterministic frame fixtures and hashes for mode/sprite regressions.

SWIFT / METAL FRONTEND
8. Implement the `MTKView` renderer hosted through `NSViewRepresentable`.
9. Acquire latest completed frame, copy it into renderer-owned upload memory, release the C frame lease, upload to a Metal texture, and render with an appropriate sampler.
10. Preserve display aspect ratio and border geometry. Implement fit, integer scaling, nearest-neighbor, and optional smooth scaling.
11. Support window resizing and fullscreen without changing emulated raster dimensions.
12. Add palette selection and a basic optional shader pipeline. CRT effects remain optional and cannot alter C core pixels.
13. Ensure Metal work/resources are managed on the correct frontend thread/actor. No Metal types cross into C.
14. Handle no-frame-yet, machine paused, renderer teardown, and app window close safely.

APPLICATION EXPERIENCE
15. Add a Settings window, a first-run setup screen with drag-and-drop for ROMs, warp mode, separate soft reset and power cycle, border modes, scalers and screenshots. Move paths and the program counter out of the main window.
16. Add a headless runner that loads a program, runs it and compares the frame with a stored one.

TESTING
- Test VIC register reads/writes, all implemented display modes, palette indexing, sprite positioning/expansion/priority/collisions, raster interrupts, and framebuffer bounds.
- Test frame lease acquire/release and producer behavior under slow/paused rendering.
- Test renderer aspect ratio and texture upload using generated frame fixtures.
- Verify frame rendering does not mutate machine hardware state.
- Run C unit tests and Swift/XCTest tests.

Do not claim raster-cycle accuracy for behavior deferred to Phase 6. Do not proceed to Phase 4. Finish with completion report and list of VIC-II limitations.
```

**Phase 3 gate:** BASIC display and deterministic test images render through Metal; frame exchange is bounded and race-safe; window scaling does not alter emulated resolution.

---

# 6. Phase 4 — CIA, keyboard, and joystick ✅ Done

**Goal:** Implement CIA behavior and connect native macOS keyboard/game-controller events to the emulated C64 input matrix and joystick pins.

```text
Implement Phase 4 — CIA, keyboard, and joystick — from SPECS.md and PLAN.md.

Inspect the Phase 0 AppKit input shell, Phase 2 machine interfaces, and Phase 3 VIC/Metal integration. Keep input semantics and CIA hardware in C; AppKit/GameController capture and mapping in Swift. Do not implement SID audio or IEC drive communication in this phase.

C CORE
1. Implement CIA 1 and CIA 2 register maps, port data and direction registers, timers A/B with their start, reload and underflow delays as pipeline stages, interrupt masks/status, serial shift-register foundations, and TOD behavior to the selected accuracy.
2. Implement port pin resolution and active-low input semantics.
3. Implement the 8x8 keyboard matrix scanning and CIA 1 joystick line integration.
4. Implement CIA 2 port A VIC-II bank selection and expose IEC pin state endpoints for Phase 9.
5. Implement Restore as the appropriate NMI input path, not as an ordinary keyboard matrix key.
6. Add tests for timer modes, interrupts, DDR behavior, simultaneous inputs, matrix scanning, and bank selection.

SWIFT INPUT
7. Implement a custom keyboard-capable AppKit NSView hosted via NSViewRepresentable. Ensure it can become first responder and capture keyDown/keyUp/modifier transitions.
8. Map physical macOS key codes to abstract C64 key identifiers. Provide a symbolic profile (default) and a positional one, keep mappings in a testable value type and persist the selected profile. Add paste-as-typing and joystick port swap.
9. Define key-repeat behavior and handling for Shift, Control, Commodore, Run/Stop, Restore, and function keys.
10. Release all pressed keys on focus loss, window deactivation, or app deactivation.
11. Integrate GameController discovery, connect/disconnect, d-pad, thumbstick dead zones, and configurable buttons for joystick ports 1 and 2.
12. Release all joystick lines on controller disconnect. Keep GameController types out of C.
13. Add optional keyboard-as-joystick mapping and a virtual keyboard view only if it fits the phase scope without destabilizing input handling.

TESTING
- Unit-test CIA registers, timers, IRQ/NMI behavior, port resolution, matrix scanning, Restore, and VIC bank switching.
- Unit-test host-key-to-C64 mapping, modifiers, key-up symmetry, focus-loss release, gamepad mappings, dead zones, and disconnect cleanup.
- Add integration tests proving typed BASIC input reaches CIA 1 and joystick test input reaches the correct port.
- Run C and Swift test suites.

Do not start Phase 5. Finish with the required completion report and list any key mappings that remain intentionally unsupported.
```

**Phase 4 gate:** Interactive keyboard entry in BASIC and deterministic joystick test input work; CIA timer/interrupt tests pass; focus loss cannot leave stuck keys.

---

# 7. Phase 5 — SID audio and AVFoundation output ✅ Done

**Goal:** Implement a functional SID model and stable macOS audio output using a bounded C ring buffer.

```text
Implement Phase 5 — SID audio and AVFoundation output — from SPECS.md and PLAN.md.

Inspect the current scheduler and Swift controller. SID sample production must be based on emulated chip time. AVFoundation only consumes generated PCM. Do not use AVAudioEngine callback timing as the SID clock.

C CORE
1. Implement SID register map and mirrors, three oscillators, triangle/sawtooth/pulse/noise waveforms, frequency, pulse width, gate, sync, ring modulation, oscillator phase, and noise state.
2. Implement ADSR envelope behavior with register timing and retrigger edge cases to the documented functional level.
3. Implement a first-pass filter model with cutoff/resonance/routing and global volume.
4. Support 6581 and 8580 machine profiles. Clearly document digital approximations and unsupported analog characteristics.
5. Implement sample generation tied to master-cycle time using a rational/phase accumulator. Support at least 44.1 kHz and 48 kHz.
6. Implement a preallocated bounded SPSC PCM ring buffer. Producer is the emulation worker; consumer is the audio render callback. Define atomics/memory ordering, wraparound, capacity, overflow, and underrun behavior.
7. Expose a non-blocking C audio read function. On underrun, fill the requested remainder with silence. Expose lock-free diagnostic counters.
8. Flush/reset output buffering safely on pause/resume/reset/state restore and sample-rate reconfiguration.
   Nudge the sample rate from the ring's fill level to absorb drift against the audio device.

SWIFT / AVFOUNDATION
9. Build an AVAudioEngine output path using AVAudioSourceNode (or a justified Audio Unit alternative) that reads directly from the C audio ring.
10. Preconfigure callback state and buffer format before engine start. Do not allocate, log, access UI state, dispatch synchronously, perform I/O, or take contended locks in the render callback.
11. Negotiate device sample rate and channel format. If conversion is needed, make the resampling boundary explicit and test it.
12. Implement enable/disable, mute, volume, engine interruption/restart, and graceful silent fallback if device initialization fails.
13. Ensure volume is host-side gain and does not alter SID registers.
14. Keep AVFoundation/Audio Unit types in Swift only.

TESTING
- Unit-test oscillator frequencies/waveforms, envelopes, sync/ring modulation, register behavior, sample phase, filtering basics, and deterministic sample output.
- Test ring wrap, full/empty conditions, non-blocking read, underrun silence, and producer/consumer stress under Thread Sanitizer where supported.
- Test audio failure, interruption/restart, pause/resume, and no-audio operation.
- Add a small known SID program or synthetic register fixture; verify sample output numerically and listen manually where hardware is available.

Do not claim analog-perfect SID emulation. Do not start Phase 6. Finish with completion report, including callback safety review and actual audio tests performed.
```

**Phase 5 gate:** SID fixtures produce deterministic samples and audible output; audio callback is bounded/non-blocking; silent emulation continues when AVFoundation is unavailable.

---

# 8. Phase 6 — CPU/VIC-II timing and compatibility ✅ Done

**Goal:** Upgrade functional execution into timing-aware CPU/VIC-II cooperation using a master-cycle scheduler and bus arbitration.

```text
Implement Phase 6 — CPU/VIC-II timing and compatibility — from SPECS.md and PLAN.md.

This is a high-risk architectural phase. First inspect existing CPU execution, bus calls, VIC pipeline, CIA/SID clocking, and tests. Before large changes, write a short design note listing the timing gaps that remain after Phase 3 and how each will be closed and tested. Do not replace components wholesale unless the design proves it necessary.

IMPLEMENT
1. Establish a single master-cycle counter and data-driven PAL/NTSC timing profiles.
2. The 6510 already performs one bus access per cycle and Phase 3 drives the VIC-II per cycle. Verify both rather than replacing them.
3. Close the gaps in VIC-II fetches, badlines, sprite DMA, BA/AEC behavior and CPU bus availability.
4. Implement CPU/VIC shared-bus arbitration, including cases where CPU read/write cycles are treated differently.
5. Synchronize CIA timers, SID oscillator/envelope/filter progression, and interrupt lines to master time.
6. Preserve mid-instruction state and bus cycle for save-state/debugger work in Phase 8.
7. Maintain deterministic execution under fixed initial state and ordered input events.
8. Update host pacing only where needed. The Swift worker converts monotonic elapsed host time into cycle budgets; the C core remains independent of host time.
9. Add raster event tracing and optional bus-cycle trace hooks that do not allocate or format strings in the hot path.
10. Document which timing behaviors are cycle-accurate and which remain approximate.

VALIDATION
- Add tests for CPU bus sequences, branch/page-cross cycles, IRQ/NMI timing, badlines, sprite DMA, BA/AEC arbitration, raster compare, and CPU/VIC fetch collisions.
- Run PAL and NTSC profile tests and compare frame/cycle counts to documented profile data.
- Use known timing test software where legally available and record provenance.
- Capture regression traces for representative cases.
- Run sanitizers and performance benchmarks. Check that real-time PAL/NTSC is achievable on documented baseline hardware; report actual results.
- Re-run CPU, VIC, CIA, SID, and integration suites.

Do not call the whole emulator cycle-accurate unless the full relevant behavior is validated. Do not start Phase 7. Finish with the design note, completed behaviors, gaps, test evidence, and migration risks.
```

**Phase 6 gate:** Bus-cycle CPU and VIC-II arbitration tests pass for documented cases; PAL/NTSC profiles behave deterministically; accuracy claims are evidence-based.

---

# 9. Phase 7 — PRG, D64, TAP, and CRT media support

**Goal:** Implement byte-buffer-driven media parsers in C and native Swift file-import/media workflows.

```text
Implement Phase 7 — PRG, D64, TAP, and CRT media support — from SPECS.md and PLAN.md.

Inspect C parser/module interfaces and Swift file/ROM services. File URLs and Data objects remain in Swift; C receives validated byte buffers and copies retained media data. Treat every imported file as untrusted.

Also let a PRG be loaded straight into memory, by drag and drop or from recent files.

C CORE
1. Implement PRG parsing/loading: two-byte load address, payload validation, address overflow checks, and explicit behavior for protected/overlaid ranges.
2. Implement D64 parser for 35-track images, optional error-byte tables, BAM, directory sectors, file chains, and extraction of supported file types. Add 40-track variants only with tests.
3. Track write protection and modified media state. Do not claim full drive emulation from D64 parsing.
4. Implement TAP version/length validation and pulse-data parsing. Connect pulse timing and datasette motor/input state to the machine.
5. Implement CRT header/chip packet parsing, cartridge type validation, bank data, and initial supported cartridge mappings.
6. Return structured parser errors with offsets/reasons. Avoid unbounded allocation and integer overflow.
7. Provide mount/eject interfaces that copy bytes into machine-owned storage or use an explicit owned media object. Also parse T64 archives and P00 containers, whose programs load like a PRG.

SWIFT FRONTEND
8. Implement native file import with SwiftUI fileImporter or AppKit panels, including security-scoped URL access when needed.
9. Add MediaManagerView for disk/tape/cartridge insertion/ejection, current media metadata, write-protection state, and recent items.
10. Persist recent file information only where bookmarks/security scope are handled correctly. Do not assume a sandboxed app can reopen arbitrary URLs without permission.
11. Display parse failures as actionable alerts with filename and reason.
12. Keep host-side D64 directory browsing usable without a 1541 ROM. Double-clicking a file in a D64 or T64 listing loads it.

Also: warp automatically while the datasette motor runs (with a setting), add a setting to pause in the background, offer run and load-only drop targets while a file is dragged over the window, and add joystick autofire.

TESTING
- Use synthetic and legally redistributable parser fixtures.
- Test valid, truncated, oversized, malformed, unsupported, and boundary-case PRG/D64/TAP/CRT inputs.
- Test D64 directory/file-chain edge cases and error-byte variants.
- Test media mount/eject ownership and that caller buffers can be released after mount.
- Fuzz parsers where practical; run ASan/UBSan.
- Test native file import, security-scoped access lifecycle, and recent-media failure handling.

Do not imply copy-protection/custom-loader support from sector-level D64 parsing. Do not start Phase 8. Finish with parser coverage, supported variants, unsupported cases, and app workflow results.
```

**Phase 7 gate:** Supported PRG/D64/TAP/CRT files parse and mount safely; malformed files fail without memory-safety defects; native file workflows work.

---

# 10. Phase 8 — Save states and debugger

**Goal:** Implement versioned deterministic state serialization and a native SwiftUI debugger that observes/controls the C machine safely.

```text
Implement Phase 8 — Save states and debugger — from SPECS.md and PLAN.md.

Inspect all current hardware components, mid-cycle CPU state, scheduler timing, media state, and the public C API. Write a state-format design before serializing components. Do not serialize native structs or Swift/frontend objects.

C CORE STATE FORMAT
1. Define a versioned binary container with magic, version, machine profile, section directory, length fields, firmware fingerprints, mounted-media identity, and checksums, with a separate version for each section.
2. Serialize each hardware component explicitly field-by-field. Exclude pointers, padding, atomics, mutexes, frame/audio buffers, host handles, Metal resources, and AVFoundation resources.
3. Include CPU micro-operation/bus-cycle state, master clock, raster phase, CIA timers/interrupt state, SID oscillators/envelopes/filter/sample phase, memory, PLA, cartridge, drive/datasette state, and relevant mounted-media state.
4. Support size query + caller-provided output buffer, or another explicit memory ownership API.
5. Validate every section length, version, enum, profile, checksum, and firmware/media compatibility before mutating the live machine.
6. Prefer transactional load: parse/validate into temporary state, then commit at a safe boundary. A rejected load must leave the existing machine usable.
7. Define audio/video buffer reset/resynchronization on restore.
8. Add deterministic round-trip tests and corruption/fuzz tests.

SWIFT PERSISTENCE/UI
9. Implement save/load file services in Swift using the app `states/` directory and native save/open panels.
10. Add named save slots, quick save/load, metadata, a screenshot thumbnail reserved in the format from the first version, automatic snapshots in a bounded ring for going back a few seconds, and clear incompatibility errors.
11. Implement debugger windows in SwiftUI: CPU registers, disassembly, memory viewer, breakpoint list, VIC-II raster/register state, CIA state, SID state, and machine status.
12. Use copied C snapshots and typed controller commands. Do not allow debugger views to read mutable C internals. Add a bus and DMA overlay on the display, and load label files for the disassembly.
13. Implement pause, resume, single-step, breakpoints, and memory inspection/editing only through worker-serialized APIs.
14. Ensure UI remains responsive with large state files and never performs file I/O on the emulation worker.

TESTING
- Save/load round-trip at machine startup, mid-program, mid-frame, and mid-instruction where supported.
- Reject truncated, corrupt, wrong-version, wrong-machine, wrong-ROM, and missing-media states.
- Verify rejected loads do not damage the current machine.
- Test breakpoint hit, continue, single-step, register snapshots, and memory inspection.
- UI tests for save/open flows and actionable error messaging.

Do not proceed to Phase 9. Finish with state-format documentation, tests, compatibility guarantees, and remaining gaps.
```

**Phase 8 gate:** Versioned save states round-trip; malformed/incompatible states are rejected transactionally; debugger safely controls and inspects the machine.

---

# 11. Phase 9 — Full 1541 drive emulation

**Goal:** Implement the 1541 as a separately clocked computer connected through a modeled IEC bus. Do not replace it with host-side file shortcuts.

```text
Implement Phase 9 — Full 1541 drive emulation — from SPECS.md and PLAN.md.

Inspect the Phase 7 D64 model, CIA 2 IEC endpoints, machine scheduler, save-state design, and available drive firmware/profile information. Start with an architecture note that identifies drive CPU, memory, VIA, firmware, IEC, disk mechanics, and timing boundaries. Do not claim full drive compatibility until the drive ROM executes and protocol behavior is tested.

IMPLEMENT INCREMENTALLY
1. Create a separate drive machine object with its own 6502-family CPU state, RAM, ROM mapping, clock, and reset behavior.
2. Implement the required VIA 6522 devices, timers, ports, interrupt behavior, and serial/parallel line interactions.
3. Add the 1541 firmware ROM loading path in the Swift Firmware Manager. Validate against the selected drive ROM profile and fingerprint when known. Use user-supplied firmware only.
4. Implement a shared IEC bus model with line state, open-collector semantics, and endpoint observation. Connect C64 CIA 2 and drive VIA pins through the bus rather than direct shortcuts.
5. Boot and execute drive firmware. Add tests for CPU, VIA, and firmware startup.
6. Implement disk image interaction and drive DOS command behavior incrementally. Keep host D64 parser functionality separate.
7. Add rotational/track timing and GCR/bit-level behavior as required by target compatibility. Clearly distinguish sector-image emulation from track-level emulation.
8. Add drive state to save-state serialization and restore compatibility checks.
9. Expose drive status/activity and disk controls through native SwiftUI media UI.
10. Keep drive execution coordinated through the master timing model or a documented rational clock relationship.

TESTING
- Unit-test drive CPU, ROM mapping, VIA timers/interrupts/ports, IEC line resolution, and disk mechanics.
- Test standard DOS commands through the emulated IEC protocol.
- Test read/write behavior and write protection.
- Test drive save-state round-trip.
- Run a documented compatibility set and distinguish standard KERNAL DOS access from custom fast loaders/protection schemes.
- No drive ROM binaries may be committed unless redistribution rights are proven.

Do not start Phase 10. Finish with architecture notes, tested DOS operations, unsupported drive behaviors, and firmware requirements.
```

**Phase 9 gate:** Drive firmware executes; standard IEC/DOS operations work for the documented test set; drive timing and limitations are described accurately.

---

# 12. Phase 10 — Accuracy, polish, and release hardening

**Goal:** Improve compatibility, finish native macOS UX, strengthen security/reliability, and prepare a documented release.

```text
Implement Phase 10 — Accuracy, polish, and release hardening — from SPECS.md and PLAN.md.

Inspect the full implementation, all phase reports, compatibility results, crash/bug lists, and user-facing documentation. Do not use this phase as a pretext for arbitrary rewrites. Prioritize issues supported by tests, actual software compatibility failures, or clear UX defects.

ACCURACY
1. Improve documented VIC-II revision-specific and undocumented behavior based on reliable references and regression tests.
2. Improve SID 6581/8580 differences, nonlinear behavior, filter models, and combined waveforms with explicit test evidence.
3. Expand cartridge types only with validated mapping/behavior.
4. Improve 1541 track/GCR/rotational timing only where compatibility needs justify it.
5. Add tests before fixes and preserve prior regression baselines.
6. Update `docs/compatibility.md` with supported chip profiles, tested software/test suites, known incompatibilities, and exact accuracy qualifications.

NATIVE MACOS POLISH
7. Refine SwiftUI menus, commands, toolbar, settings navigation, firmware/media managers, save-state UI, and debugger windows.
8. Improve keyboard profile editor, modifier behavior, key release on focus changes, and GameController configuration.
9. Improve Metal scaling, palette options, optional CRT shaders, fullscreen, high-DPI behavior, and resource lifecycle.
10. Improve AVFoundation interruption handling, audio settings, underrun reporting, and mute/volume controls.
11. Add accessibility labels, keyboard navigation, appropriate errors, and native app behavior.
12. Verify user data and ROM paths across app upgrades and changes in working directory.

Optional, only if release hardening is not at risk (PLAN.md 10.4): video recording, more CRT effects, mouse and paddles, REU, and run-ahead.

RELEASE HARDENING
13. Run C and Swift static analysis, ASan/UBSan, Thread Sanitizer where supported, parser fuzzing, and long-duration stability tests.
14. Verify CMake and SwiftPM source manifests and C17 flags remain aligned.
15. Test Debug and Release builds on every claimed macOS architecture and deployment target.
16. Measure PAL/NTSC performance and audio underrun behavior on documented baseline hardware.
17. Review permissions, sandbox/security-scoped file access, signing, notarization readiness, crash behavior, and clean shutdown.
18. Generate third-party notices and ensure no proprietary ROMs/software are bundled.
19. Update README, docs, supported format matrix, installation/firmware setup, troubleshooting, and known limitations.
20. Remove dead code and development-only UI only when tests prove it is unused; do not remove diagnostics that support hardware development.

VALIDATION
- Run all C Unity and Swift XCTest/UI tests.
- Run all configured static analysis and sanitizers.
- Run parser fuzzers for an agreed time/budget and report exact coverage/results.
- Verify a cold launch with no ROMs, firmware setup, BASIC boot with user ROMs, media import, save/load, debugger, audio, input, and shutdown.
- Test supported PAL/NTSC profiles and controller hot-plug.
- Verify release artifact contents and licensing.

Do not claim universal C64 compatibility. Finish with a release-readiness report, measured performance, tested architectures, supported formats/hardware, known issues, and any release blockers.
```

**Phase 10 gate:** Release builds and tests pass for the documented macOS targets; UX and lifecycle are stable; compatibility and firmware requirements are accurately documented.

---

# 13. Reusable follow-up prompts

## 13.1 Inspect the current phase before implementation

```text
Read AGENTS.md, SPECS.md, PLAN.md, and PROMPTS.md. Inspect git status, repository structure, current phase report, build targets, and tests. Identify what is already complete, what is incomplete, and any mismatch with the specification. Do not edit files yet. Return a concise implementation plan for the requested phase only, including files likely to change, risks, tests, and acceptance criteria.
```

## 13.2 Review and correct the current implementation

```text
Review the current phase implementation against AGENTS.md, SPECS.md, PLAN.md, and its PROMPTS.md phase prompt. Inspect the actual diff and run relevant tests. Identify correctness defects, missing edge cases, ownership/lifetime problems, data races, hot-path allocations, API leaks, and architecture violations. Fix confirmed issues, add regression tests, and rerun affected tests. Do not start the next phase. Report exact commands and results.
```

## 13.3 C core architecture review

```text
Perform a focused architecture review of the C17 core. Check strict C17 compliance, public C API stability, opaque handle use, explicit ownership, error propagation, module coupling, bus access design, master-cycle timing, determinism, hot-path allocation, memory safety, save-state portability, and thread-safety claims. Verify that no Apple framework, filesystem, Swift, or frontend dependency has entered the core. Do not make broad changes without evidence. Provide prioritized findings with file/line references and fix critical issues with tests.
```

## 13.4 Swift/macOS frontend architecture review

```text
Review the SwiftUI frontend against the architecture. Verify SwiftUI views do not call mutable C APIs directly; EmulatorController serializes machine mutations; Metal frame leases are acquired/released correctly; renderer-owned upload memory is used; AppKit keyboard focus and key release are handled; GameController disconnect releases inputs; audio render callback performs no allocation, blocking, file I/O, logging, dispatch, or UI access; and filesystem/ROM/media/state operations stay in Swift services. Check actor/thread boundaries, pointer lifetimes, shutdown ordering, and UI responsiveness. Fix confirmed defects and add tests.
```

## 13.5 C17 memory-safety audit

```text
Audit the changed C modules for out-of-bounds access, integer overflow, invalid shifts, signed overflow, use-after-free, double free, uninitialized reads, aliasing violations, data races, and unsafe parsing. Run ASan/UBSan and static analysis where available. For every confirmed bug, add a regression test. Do not suppress analyzer findings without a documented explanation.
```

## 13.6 Firmware/ROM diagnostic

```text
Inspect the ROM path resolution and firmware manager without exposing ROM contents. Verify the default macOS Application Support path, EMU_C64_HOME absolute-path validation/fallback, paths.rom_directory resolution, relative/absolute per-ROM overrides, expected sizes (BASIC 8 KiB, KERNAL 8 KiB, character 4 KiB, drive profile-specific), SHA-256 computation, unrecognized-hash handling, C-side defensive validation/copying, missing-firmware UI, and no implicit search of bundle/current directory. Do not read or print proprietary ROM bytes. Report resolved paths and validation status only.
```

## 13.7 Timing/performance investigation

```text
Investigate the reported timing/performance issue. Inspect the scheduler, master-cycle counters, worker pacing, audio ring, video frame exchange, and relevant instrumentation. Establish a reproducible measurement before changing code. Separate emulated-time correctness from host pacing and UI/render performance. Add a benchmark or regression test, implement the smallest correct fix, and report measured before/after results with hardware/software environment. Do not silently drop emulated cycles.
```

## 13.8 Phase acceptance audit

```text
Audit the current phase against every acceptance criterion in SPECS.md and PLAN.md. For each item mark PASS, FAIL, or NOT TESTED and provide evidence: implementation files, test names, and actual command output. Run missing tests where practical. Do not infer a pass from code inspection alone when the criterion requires runtime evidence. Do not begin the next phase. List blockers and the exact work needed to close them.
```

## 13.9 Prepare a handoff for another session

```text
Prepare a concise engineering handoff. Record current phase, implemented modules, important public APIs, ownership/threading rules, build/test commands, latest actual results, known failing tests, unresolved design decisions, uncommitted changes, ROM/data-path status, and exact next tasks. Update the relevant phase report or docs. Do not claim work was committed unless git confirms it.
```

---

# 14. Phase completion checklist

Use this checklist at the end of every phase:

- [ ] Read and followed `AGENTS.md`.
- [ ] Implemented only the requested phase.
- [ ] Reviewed git diff and preserved unrelated changes.
- [ ] C17 core builds with extensions disabled.
- [ ] Swift/Xcode build passes when frontend integration changed.
- [ ] Unity tests pass.
- [ ] XCTest/UI tests pass when frontend code changed.
- [ ] Relevant sanitizers/static analysis/formatters were run or limitations recorded.
- [ ] No C++ outside `frontends/wx/`, and no Objective-C++/raylib/raygui/SDL/ImGui, was introduced.
- [ ] No Apple framework or filesystem dependency entered the C core.
- [ ] Ownership, pointer lifetime, and threading contracts are documented.
- [ ] ROM/media/state data paths comply with `SPECS.md`.
- [ ] Documentation and acceptance checklist are updated.
- [ ] Completion report includes actual commands/results and known limitations.
- [ ] No subsequent phase was started without authorization.

---

# 15. Phase 11 — wxWidgets frontend

Run one step at a time.

```text
Read AGENTS.md, SPECS.md §33 and PLAN.md Phase 11. Implement only step 11.<N>.

First inspect git status, the public C headers, and the Swift code and XCTest cases that already do what this step needs (under macos/). Match that behavior; report any difference you find necessary before making it. State the files you will add and the dependencies with their pinned versions and licenses, and ask before downloading any.

Keep all C++ under frontends/wx/. Change the core only for something both frontends need, in C17 with tests. One worker thread owns the machine; the audio callback only reads the ring.

Meet the step's gate with evidence: build with C64_BUILD_WX on and off, run the C tests and the new C++ tests, and run the application. Record what you could not check on each platform. Update the documentation and do not start the next step.
```
