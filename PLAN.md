# Emu C64 — Phased Development Plan

**Product target:** Native macOS Commodore 64 emulator  
**Frontend:** Swift + SwiftUI  
**Emulation core:** ISO C17  
**Graphics:** Metal + MetalKit  
**Audio:** AVFoundation / AVAudioEngine  
**Build/test:** Xcode + local Swift package; CMake + Unity

This plan is the implementation sequence for `SPECS.md`. The matching Claude Code execution prompts are in `PROMPTS.md`; persistent coding-agent requirements are in `AGENTS.md`.

## 1. Delivery strategy

Build a usable but progressively more accurate emulator. Establish the native application and the independent C core first, then implement hardware in dependency order. Do not delay the first bootable machine until every peripheral exists. At each phase, preserve a buildable/testable repository and a clear acceptance gate.

The project has two parallel but tightly coordinated codebases:

- **C17 core:** owns emulated hardware, deterministic timing, media interpretation, frame/audio production, and state serialization.
- **SwiftUI application:** owns macOS application behavior, filesystem access, firmware/media selection, emulation worker orchestration, Metal presentation, audio-device integration, input capture, and user experience.

The two halves meet only at the documented public C API. The C core must remain usable without the macOS app.

## 2. Phase dependency map

```text
Phase 0  Repository + C17 package + SwiftUI shell + data paths  ✅
   |
   v
Phase 1  CPU + base memory/bus  ✅
   |
   v
Phase 2  PLA + firmware + machine reset + BASIC boot  ✅
   |
   v
Phase 3  VIC-II functional video + Metal presentation  ✅
   |
   v
Phase 4  CIA + keyboard + joystick  ✅
   |
   v
Phase 5  SID + AVFoundation audio  ✅
   |
   v
Phase 6  Master-cycle timing + CPU/VIC-II arbitration  ✅
   |
   v
Phase 7  PRG + D64 + TAP + CRT media support
   |
   v
Phase 8  Save states + native debugger  ✅
   |
   v
Phase 9  Full 1541 drive computer + IEC bus  ✅
   |
   v
Phase 10 Accuracy + macOS polish + release hardening
```

Some work can be developed in parallel only when interfaces are already agreed and the phase gate is not weakened. Examples: SwiftUI settings shell can be built while C CPU tests are in progress; synthetic Metal frame upload can be developed before VIC-II output exists; media UI layout can be developed before parsers. Do not parallelize work that changes the same C API, machine ownership, timing model, or threading contract without coordination.

## 3. Global engineering gates

Every phase must preserve these properties:

1. C17 is enforced for every first-party C compilation.
2. No C++ or Objective-C++ enters the repository, except C++ under `frontends/wx/` (Phase 11).
3. No raylib, raygui, SDL, Dear ImGui, or rlImGui dependency is introduced.
4. Apple frameworks remain in the Swift frontend; the C core is framework-independent.
5. The C core does not access the filesystem. Swift reads bytes and passes them to C APIs.
6. The emulator worker is the sole owner of mutable machine state.
7. Audio callbacks and video frame publication are bounded and have explicit ownership/lifetime rules.
8. No ROM image is bundled, downloaded, fabricated, or modified.
9. Every phase adds tests and updates relevant documentation.
10. Completion reports describe actual commands/results, not assumed success.

## 4. Phase 0 — Repository, C17 core package, and native macOS shell ✅ Done

**Status (2026-12-14): ✅ done.** CI has run on GitHub since 2026-12-16.

### Objective

Create the complete development foundation: CMake C17 core, Unity tests, Swift package integration, native SwiftUI app, initial Metal view shell, CI, and application-data/ROM-directory services.

### Work packages

**0.1 Repository and build foundation** ✅

- Establish the repository structure from `SPECS.md`.
- Add top-level CMake project with `LANGUAGES C`, C17 required, extensions disabled, and Debug/Release presets.
- Create `c64_core` static-library target and `c64_core_tests` Unity executable.
- Pin Unity and document its license.
- Add compiler warnings, formatting, static analysis, and sanitizer options.
- Create the local `Packages/C64Core` Swift package with a C target and public module/header.
- Ensure the app's SwiftPM target and CMake target compile the same C source tree with the same public headers and C17 standard.
- Add a verification script/test to detect source or compile-setting drift.

**0.2 Native application shell** ✅

- Create the Xcode macOS app project and `EmuC64` scheme.
- Add SwiftUI app entry, main window, app model, and emulator-controller placeholder.
- Import `C64Core` from the local package and verify a C API call from Swift.
- Implement native menu/command structure and a resizable main window.
- Add the `NSViewRepresentable`/`MTKView` shell with a Metal clear/present path.
- Do not implement C64 hardware in this phase.

**0.3 App data and configuration** ✅

- Resolve Foundation Application Support directory.
- Implement absolute `EMU_C64_HOME` override and fallback diagnostics.
- Create `roms/c64`, `roms/drive1541`, `media`, `states`, `screenshots`, and `logs` directories idempotently.
- Implement versioned Codable config and path resolution for ROM root/per-ROM values.
- Decide and document direct-distribution versus App Sandbox behavior, entitlements, and the effective Application Support location. Validate EMU_C64_HOME accessibility under the chosen policy.
- Do not create firmware files.

**0.4 Quality workflow** ✅

- Add XCTest path/config tests and C Unity smoke tests.
- Add CI for the available macOS/Xcode runners.
- Document setup/build/test commands and current platform/architecture coverage.

### Deliverables

- CMake project and presets.
- Unity test target.
- Local `C64Core` Swift package and public C module.
- Xcode SwiftUI app shell with native window/menu and Metal view placeholder.
- Foundation path service and configuration model.
- `docs/roms.md`, README, CI, formatting/static analysis configuration.

### Acceptance gate

- C17 core configures/builds/tests independently.
- SwiftUI app launches and imports/calls the C API.
- Metal view displays a clear color and tears down safely.
- Data directories are created at the correct location.
- Absolute/relative/invalid `EMU_C64_HOME` cases are tested.
- No hardware feature is falsely claimed.

### Exit risks

- Xcode/SwiftPM cannot import the local C module cleanly.
- CMake and SwiftPM compile different source sets or standards.
- Data paths are derived from current working directory or bundle.

Do not proceed until all are resolved or explicitly documented as blockers.

## 5. Phase 1 — Core types, bus, memory, and 6510 CPU ✅ Done

**Status (2026-12-14): ✅ done.** The seven unstable undocumented opcodes were added during Phase 6; `ANE` and `LXA` are approximate ([docs/cpu-6510.md](docs/cpu-6510.md)).

### Objective

Implement the 6510 CPU and minimal memory/bus foundation with comprehensive tests.

### Work packages

**1.1 Core contracts** ✅

- Define public result/error types, machine configuration structures, address/cycle types, and opaque machine/component handles.
- Document ownership, pointer lifetime, error behavior, and thread-safety.
- Design CPU/bus representation to support future bus-cycle execution.

**1.2 Memory and bus** ✅

- Implement 64 KiB base RAM for isolated CPU tests.
- Implement source-aware bus read/write operations.
- Establish I/O and external memory-view interfaces without implementing device behavior.
- Add boundary and mirroring test scaffolding.

**1.3 6510 CPU** ✅

- Implement A/X/Y/PC/SP/P registers.
- Implement official NMOS 6510/6502 instructions and addressing modes.
- Implement flags, stack, branches, page crossing, decimal arithmetic, reset, IRQ, and NMI.
- Implement `$0000/$0001` processor port registers and pin/DDR semantics.
- Define deterministic handling for all opcode bytes; document undocumented/unstable cases.
- Add minimal disassembly and instruction/bus tracing.

### Deliverables

- CPU module and public/private interfaces.
- Memory/bus module.
- CPU trace/disassembler foundation.
- Unit tests for each official opcode/addressing mode and important edge cases.
- CPU behavior/limitations documentation.

### Acceptance gate

- Official CPU functional tests pass to the declared level.
- Decimal mode, interrupts, stack, branch timing, and processor port are tested.
- C core builds/tests without the macOS app.
- No C undefined behavior is detected by available sanitizers.

### Exit risks

- CPU implementation cannot later model bus-cycle arbitration.
- Functional tests omit important flags/addressing edge cases.
- Undocumented opcode support is misrepresented.

## 6. Phase 2 — PLA, ROM management, machine reset, and BASIC boot ✅ Done

**Status (2026-12-14): ✅ done.** BASIC boot is checked with user-supplied ROMs on PAL and NTSC. No ROM revision is recognized yet.

### Objective

Assemble CPU, memory, PLA, and user firmware into a bootable C64 machine.

### Work packages

**2.1 Machine profile and PLA** ✅

- Define C64 machine profiles and PAL/NTSC profile data.
- Implement processor-port-driven PLA mapping.
- Implement BASIC/KERNAL/character ROM overlays, RAM visibility, I/O decode, cartridge-line inputs, and documented open-bus behavior.
- Separate CPU memory view from VIC-II memory access.

**2.2 Firmware pipeline** ✅

- Implement Swift firmware discovery and path overrides.
- Validate BASIC 8 KiB, KERNAL 8 KiB, character ROM 4 KiB, and profile-dependent 1541 firmware sizes.
- Compute SHA-256 in Swift through CryptoKit.
- Pass firmware bytes and fingerprints into the C API; C validates and copies them.
- Add native Firmware Manager view with statuses, paths, browse buttons, and diagnostics.

**2.3 Machine lifecycle** ✅

- Implement machine create/configure/power-on/reset/power-off.
- Implement reset vector and processor-port initial state.
- Add machine-level tests using synthetic ROM fixtures.
- Verify BASIC boot with lawfully obtained user firmware when available.

### Deliverables

- PLA and memory mapping implementation.
- Firmware loading C API.
- Swift ROM path/validation/manager services.
- Machine lifecycle and reset.
- `docs/roms.md` and troubleshooting instructions.

### Acceptance gate

- Banking and ROM mapping tests pass.
- ROM path overrides and validation are correct.
- App starts without ROMs and provides actionable instructions.
- With user-supplied compatible ROMs, C64 reaches BASIC READY and executes simple BASIC commands.

### Exit risks

- ROM files are found through implicit/brittle paths.
- C core retains pointers into temporary Swift `Data` memory.
- Unknown ROM hashes are incorrectly identified as a known revision.

## 7. Phase 3 — VIC-II functional video and Metal presentation ✅ Done

**Status (2026-12-14): ✅ done.** The VIC-II is not proven cycle-accurate ([docs/timing.md](docs/timing.md)). The Settings window and setup screen have not been checked by eye.

### Objective

Generate C64 video frames in C and present them efficiently through a native Metal display view.

### Work packages

**3.1 VIC-II model** ✅

- Drive the chip from a per-cycle table, one per chip model; no line or frame renderer.
- Add the CPU's RDY input and per-source IRQ and NMI lines, and stall the CPU for badlines and sprite fetches.
- Return the VIC-II's last first-half fetch on open bus.
- Implement register access, raster progression, and interrupts.
- Implement text, multicolor text, bitmap, multicolor bitmap, and extended-color text modes.
- Implement palette, border, background, scrolling, and video matrix/character fetches.
- Implement eight sprites, expansion, multicolor, priority, and collision flags.
- Implement VIC-specific memory view and bank mapping.

**3.2 Frame publication** ✅

- Define packed framebuffer format, dimensions, stride, visible area, sequence number, and palette contract.
- Implement bounded triple-buffer/lease exchange.
- Ensure the emulation producer never blocks on renderer consumption.
- Add deterministic frame fixtures and hashes.

**3.3 Metal renderer** ✅

- Complete `MTKView` integration through `NSViewRepresentable`.
- Acquire frame, copy into renderer-owned upload memory, release frame lease, update Metal texture, and draw.
- Implement aspect-preserving and integer scaling.
- Add display settings and optional Metal shader hooks.

**3.4 Application experience** ✅

- Add a Settings window (⌘,) covering machine type, SID model, video and ROMs.
- Add a first-run setup screen and drag-and-drop for ROM files.
- Add warp mode, and separate soft reset from power cycle.
- Move file paths and the program counter out of the main window.
- Add border display modes, scalers and scanlines, and screenshots.

### Deliverables

- VIC-II implementation on a per-cycle sequencer.
- Frame lease API and tests.
- Metal renderer and display settings.
- Video test fixtures and compatibility notes.

### Acceptance gate

- BASIC and video test programs render.
- Sprite modes and key collision cases pass tests.
- Resize/fullscreen/scaling do not alter emulated resolution.
- Frame exchange does not block or race.
- A headless runner loads a program, runs it and compares the frame with a stored one.

### Exit risks

- Renderer reads a reused C buffer after lease release.
- VIC-II rendering is incorrectly coupled to SwiftUI/Metal.
- A per-cycle sequencer is advertised as cycle exact before timing tests show it.

## 8. Phase 4 — CIA, keyboard, and joystick ✅ Done

**Status (2026-12-16): ✅ done, except 4.3.** Controller buttons can be remapped, but no physical gamepad has been tried. Focus loss and deactivation are covered by automated tests, not by a manual test.

### Objective

Implement CIA hardware and a robust native input path for typing and joystick control.

### Work packages

**4.1 CIA devices** ✅

- Implement CIA 1/CIA 2 registers, ports, DD registers, timers, interrupts, serial/TOD foundations.
- Model timer start, reload and underflow delays as pipeline stages.
- Implement keyboard matrix scanning and active-low joystick lines.
- Implement CIA 2 VIC bank bits and IEC endpoints.
- Implement Restore/NMI behavior.

**4.2 AppKit keyboard integration** ✅

- Implement focusable AppKit display view.
- Capture keyDown/keyUp and modifier transitions.
- Add mapping profiles: symbolic (default) and positional.
- Add paste-as-typing, a virtual keyboard, joystick port swap and a keyboard joystick.
- Implement Run/Stop, Restore, Commodore, function keys, modifier combinations, and key-repeat policy.
- Release stuck keys on focus/window/app deactivation.

**4.3 GameController integration** ⚠️ Partly done (button mapping and release on disconnect are in and tested; a physical controller has not been tried)

- Discover controllers and track connection lifecycle.
- Map d-pad, sticks, and buttons to joystick ports.
- Add dead-zone and mapping configuration.
- Release all lines on disconnect.

### Deliverables

- CIA 1/CIA 2 modules and tests.
- Keyboard matrix and Restore path.
- AppKit keyboard adapter and mapping model.
- GameController adapter and settings.

### Acceptance gate

- User can type in BASIC.
- Modifier and special-key mappings match the documented default profile.
- Joystick test program receives configured active-low signals.
- Focus loss and disconnect do not leave stuck inputs.

### Exit risks

- SwiftUI focus handling drops key-up events.
- Restore incorrectly behaves as an ordinary matrix key.
- AppKit/GameController identifiers leak into C core.

## 9. Phase 5 — SID audio and AVFoundation output ✅ Done

**Status (2026-12-14): ✅ done.** The SID is an approximation, the 6581 filter and combined waveforms especially ([docs/timing.md](docs/timing.md)). Audio device changes are handled but have not been tried, and the output always uses the device's sample rate.

### Objective

Generate SID PCM in C based on emulated time and play it through a safe native macOS audio path.

### Work packages

**5.1 SID functional model** ✅

- Implement register map and mirrors.
- Implement three oscillators and triangle/saw/pulse/noise waveforms.
- Implement phase, frequency, pulse width, sync, ring modulation, ADSR, global volume, and first-pass filter model.
- Add 6581 and 8580 profiles.
- Implement sample-rate phase accumulator tied to master cycles.
- Nudge the sample rate from the ring's fill level to absorb drift against the audio device.

**5.2 Bounded audio transport** ✅

- Implement preallocated SPSC ring buffer.
- Define producer/consumer contract, atomics, capacity, overflow, and underrun behavior.
- Expose a non-blocking C audio read function and diagnostics.

**5.3 AVFoundation output** ✅

- Configure AVAudioEngine and AVAudioSourceNode (or a justified Audio Unit equivalent).
- Read samples directly from C ring in the render callback.
- Handle sample rate, channel layout, volume, mute, interruption, and silent fallback.
- Ensure callback is allocation-free, bounded, non-blocking, and free from UI/actor/file/logging access.

### Deliverables

- SID core and tests.
- Audio ring and stress tests.
- AVFoundation audio service and settings.
- SID test program/fixture and audio diagnostics.

### Acceptance gate

- Synthetic and software fixtures produce deterministic sample output.
- Audible output is stable at supported rates.
- Underrun fills silence, not stale/invalid memory.
- Audio failure or disable does not stop emulation.

### Exit risks

- SID timing depends on render callback frequency.
- Callback blocks on worker/UI state.
- Producer/consumer race or ring overflow corrupts PCM.

## 10. Phase 6 — CPU/VIC-II timing and compatibility ✅ Done

**Status (2026-12-14): ✅ done.** 603 of 793 applicable VICE test programs passed then (952 of 1000 on 2026-12-25); the emulator is not cycle-accurate ([docs/timing.md](docs/timing.md)). Pointer write delays, FLD by late writes and some mode-change pixels remain open ([docs/timing.md](docs/timing.md)). Phase 8 made mid-instruction state restorable.

### Objective

Upgrade CPU and VIC-II cooperation to master-cycle and bus-cycle accuracy for documented behavior.

### Work packages

**6.1 CPU bus-cycle execution** ✅

- Confirm the CPU's existing one-access-per-cycle execution against the RDY cases.
- Expose mid-instruction state for the debugger and save-state phases.

**6.2 VIC-II raster scheduling** ✅

- Close the gaps in Phase 3's sequencer: BA/AEC edge cases, delayed register effects and chip revisions.
- Correctly model relevant read/write cycle behavior under bus stalls.

**6.3 System synchronization** ✅

- Advance CIA/SID/interrupt logic from master time.
- Validate PAL/NTSC profile counts and phase relationships.
- Keep Swift host pacing outside the C core.
- Add trace hooks and performance instrumentation without hot-path allocations.
- Sleep or schedule idle chips only if measurements show it is needed.

### Deliverables

- CPU verified against VIC-II bus stalls.
- Timing-aware VIC-II and arbitration.
- Master-cycle scheduler tests.
- `docs/timing.md` with validated behavior and known approximations.

### Acceptance gate

- CPU bus traces and VIC-II DMA/arbitration tests pass for declared cases.
- Timing-sensitive software/test suites provide documented evidence.
- Real-time performance is measured on target Mac hardware.
- Accuracy claims are bounded by actual test coverage.

### Exit risks

- Timing changes destabilize functional correctness.
- Audio/video drift due to independent clocks.
- Scheduler complexity creates nondeterministic state.

## 11. Phase 7 — PRG, D64, TAP, and CRT media support

**Status (2026-12-16): partly done.** PRG, P00, D64 and T64 are supported. TAP and CRT are postponed.

### Objective

Implement robust byte-buffer media parsers and native media import workflows.

### Work packages

**7.1 C media parsing**

- ✅ Implement PRG loader.
- ✅ Load a PRG straight into memory, by drag and drop or from recent files.
- ✅ Implement D64 parser (35 and 40 tracks), BAM/directory traversal, file extraction and optional error table. Write-protection state is left to Phase 9: images are never written.
- Implement TAP validation, pulse stream, datasette motor/transport behavior. (Postponed.)
- Implement CRT validation, chip packets, cartridge type profiles, and supported bank mappings. (Postponed.)
- ✅ Implement T64 archive and P00 container parsing: both wrap programs that load like a PRG.
- ✅ Harden parser integer arithmetic, offsets, sizes, and allocation limits, with random-damage tests for PRG, P00, D64 and T64.

**7.2 Swift media services/UI**

- ✅ Add native fileImporter/open panels and security-scoped URL handling when needed.
- Add Media Manager view for disk/tape/cartridge mount/eject and status. (Done for D64 and T64; tape and cartridge are postponed.)
- ✅ Implement recent media with valid bookmark/security-scope policy (paths only: the app is not sandboxed).
- ✅ Show structured parse errors.
- ✅ List a D64 or T64 directory in the Media Manager; double-clicking a file loads it.
- Warp automatically while the datasette motor runs, with a setting to turn this off. (Postponed with TAP.)

**7.3 Compatibility boundaries** ✅

- Document D64 host parsing versus actual 1541 drive emulation.
- Do not claim custom-loader/protection support from sector parsing.
- Keep all media bytes inside owned C media objects after mount.

**7.4 Small frontend additions (independent of the parsers)** ✅

- Add a setting to pause while the app is in the background.
- While a file is dragged over the window, show a drop overlay with two targets: run, or load without running.
- Add joystick autofire with adjustable speed. It changes only the input the machine receives.

### Deliverables

- PRG/D64/TAP/CRT parser modules and fixtures.
- Media mount/eject C API.
- Swift import/management services and UI.
- Parser fuzz targets and format documentation.

### Acceptance gate

- Valid supported media mounts and operates.
- Malformed/oversized/truncated media is rejected safely.
- D64 file browsing works without 1541 firmware.
- Media ownership survives the caller releasing its original buffer.

### Exit risks

- Malformed images cause integer overflow or out-of-bounds reads.
- File URLs stop working because security scope was not retained.
- D64 parser is mistaken for full drive emulation.

## 12. Phase 8 — Save states and debugger ✅ Done

### Objective

Implement portable state serialization and a useful native debugger without exposing internal machine state to SwiftUI.

### Work packages

**8.1 C state serialization** ✅ done

- Define versioned container and section format.
- Version each component's section separately.
- Serialize each component field-by-field.
- Include mid-cycle CPU/scheduler state, video/audio chip state, memory, media/drive state, machine profile, and firmware/media fingerprints.
- Validate all metadata and lengths before committing a load.
- Implement transactional state restore and safe output-buffer ownership.

**8.2 Swift save-state service** ✅ done (no media or drive state yet; Phase 9)

- Write/read state files under `states/`.
- Add save slots, quick save/load, metadata, and thumbnails. Reserve the thumbnail in the state format from the first version.
- Take automatic snapshots into a bounded in-memory ring and offer going back a few seconds.
- Restore only at a safe worker boundary.
- Clear/resynchronize audio/video output after restore.

**8.3 Debugger UI/API** ✅ done (see [docs/debugger.md](docs/debugger.md))

- Add CPU registers, disassembly, memory, breakpoints, trace, VIC-II, CIA, SID, and bus views.
- Add a bus and DMA overlay on the display, fed by the per-cycle trace hook.
- Load label files and show their names in the disassembly.
- Add pause, continue, step, and breakpoint commands.
- Use copied snapshots and worker-serialized APIs only.

### Deliverables

- Versioned C state serializer/deserializer.
- Save-state compatibility/error tests.
- Native save/load UI and persistence service.
- Native debugger windows and controller commands.

### Acceptance gate

- State round-trip restores equivalent emulated state.
- Corrupt/incompatible states are rejected without damaging current machine.
- Debugger commands do not race with worker execution.

### Exit risks

- Hidden internal timing state is omitted.
- State load partially mutates machine before failure.
- Swift debugger reads mutable C memory directly.

## 13. Phase 9 — Full 1541 drive emulation ✅ Done

**Status (2026-12-20): ✅ done.** 39 of 40 applicable VICE drive test programs pass (2026-12-25) ([docs/timing.md](docs/timing.md#test-programs)). The disk is byte-accurate, not bit-accurate. Open: `drive-emu-check` fails, as the read head's inertia is not modelled.

### Objective

Emulate the disk drive as a separate computer and communicate with the C64 through a modeled IEC bus.

### Work packages

**9.1 Drive hardware**

- ✅ Add drive machine object, CPU, RAM, ROM mapping, and clock profile. (`peripherals/drive1541`; 1 MHz against either master clock; Settings > Machine attaches it)
- ✅ Implement VIA 6522 devices, ports, timers, and interrupts. (`io/via`; no shift register, which the 1541 does not use)
- ✅ Add Swift firmware discovery/validation for the user-supplied drive ROM. (16 KiB, optional; the Settings toggle needs it)

**9.2 IEC bus**

- ✅ Implement shared open-collector line state. (`peripherals/iec.h`)
- ✅ Connect C64 CIA 2 and drive VIA pins.
- ✅ Test line direction/observation and protocol timing. (`test_drive.c`, and the drive's real DOS answering `73,CBM DOS V2.6 1541` with `C64_ROM_DIR`)

**9.3 Drive DOS and disk behavior**

- ✅ Boot drive firmware. (DOS runs and answers on the bus; with no disk in it reports so)
- ✅ Implement D64-backed sector access and standard DOS protocol behavior. (`peripherals/gcr`, `drivedisk`; `LOAD"$",8` and `LOAD"*",8,1` with the real DOS)
- ✅ Add write support and write protection. (`SAVE`, `SCRATCH` and `NEW` round-trip; write-back to the D64 file in the app)
- ✅ Create a blank D64, and step through the disks of a multi-disk program from a swap list. (Drive > New Blank Disk, Next/Previous Disk)
- ✅ Improve to track/GCR/rotational mechanics as supported software requires. (Byte-accurate, density zones, sync, head stepping; not bit-accurate)
- ✅ Integrate drive state into save states and UI. (`DRVE` section; Drive menu, LED and track indicator)

### Deliverables

- Drive CPU, memory, VIA, ROM loading, IEC bus, and disk subsystem.
- Drive diagnostics and Swift media UI integration.
- Drive/save-state tests and compatibility matrix.

### Acceptance gate

- ✅ Drive firmware executes.
- ✅ Standard DOS operations work through IEC for a documented test set. (`docs/development.md`, The 1541 drive)
- ✅ Limitations for custom loaders and copy protection are explicit. (`docs/media-formats.md`)

### Exit risks

- Drive is implemented as a host-side file shortcut rather than a computer.
- IEC signaling is bypassed or timing-insensitive.
- Drive ROM profile/size is assumed rather than validated.

## 14. Phase 10 — Accuracy, polish, and release hardening

**Status (2026-12-25): partly done.** Releases are published up to 0.7.15, ad hoc signed. Open: Developer ID signing and notarization, measurements on named hardware, and the items in [docs/release.md](docs/release.md#not-done).

### Objective

Improve accuracy where evidence justifies it, finish the macOS experience, and make a releasable application.

### Work packages

**10.1 Hardware accuracy** ⚠️ Partly done

- Improve VIC-II revision differences and undocumented behavior. (Undocumented behavior is improved
  as the VICE tests showed it wrong; the 6567R56A and 8565/8562 revisions are not modelled.)
- Improve SID model differences, filters, combined waveforms, and nonlinear behavior. (Noise
  writeback, the noise timing and the 8580's waveform delay are done, 147 of 167 SID programs;
  filters, combined waveforms and nonlinear behavior are open.)
- Expand cartridge profiles and drive GCR behavior where required. (Cartridges are postponed with
  CRT support; no tested software has needed more of the drive.)
- ✅ Add regressions before behavior changes and update test evidence.

**10.2 macOS application polish**

⚠️ Partly done. Done: the debugger's Step Out, editing while paused, and conditional and event
breakpoints (0.7.15); a key-by-key mapping editor, a keyboard-usable Run in the Media window,
dismissable errors and the on-screen keyboard's held state for VoiceOver. Open: saved keyboard
profiles, choosing among several game controllers, and a full VoiceOver and keyboard-only pass,
which has not been done.

- Refine native menus, commands, toolbar, settings, media/ROM managers, debugger, and save-state UI.
- Improve keyboard mappings/profile editor and controller preferences.
- Improve Metal scaling, shaders, fullscreen, high-DPI behavior, and resource lifecycle.
- Improve audio interruption, mute/volume, and diagnostics.
- Add accessibility, keyboard navigation, error messaging, and first-run setup polish.

**10.4 Optional features**

Do these only if the hardening below is not at risk. The first two were chosen to come first; neither depends on Phase 9.

- ✅ A speed setting besides warp: 50%, 100% and 200% of the machine's real speed.
- Video recording with sound, through AVFoundation.
- Play `.sid` (PSID) tune files. The C core runs the tune; the app reads the file.
- A second and third SID at configurable addresses, off by default: they are added hardware, not a stock C64.
- Record the input of a session and play it back.
- ✅ Further CRT shader effects beyond scanlines. (CRT and curved CRT)
- ✅ 1351 mouse and paddles on the control ports.
- REU memory expansion.
- Run-ahead to cut input lag; it depends on Phase 8 state serialization.

Not planned: printers, RS-232 and networking, network play, other Commodore machines, and remote-control servers. The ideas in 7.4, 8 and 10.4 come from VirtualC64 and VICE; both are GPL, so implement them independently and copy no code.

**10.3 Hardening and release**

- Run C and Swift static analysis, sanitizers, fuzzers, and long-duration stability tests.
- Verify CMake/SwiftPM source/standard alignment.
- Build Debug/Release on every claimed macOS architecture.
- Measure PAL/NTSC speed, audio underruns, frame drops, and resource use on named test hardware.
- Review entitlements, sandbox, security-scoped URL lifecycle, signing, and notarization readiness.
- Generate third-party notices; ensure no ROM/game binaries are bundled without rights.
- Finalize install, firmware setup, troubleshooting, supported formats, and compatibility documentation.

### Deliverables

- Release candidate app.
- Compatibility matrix and known-issues list.
- Performance/stability report.
- Packaging and legal/dependency notices.

### Acceptance gate

- All release-blocking tests pass.
- Supported architectures/deployment target are actually built and tested.
- Firmware/media setup and clean shutdown work.
- No known critical memory-safety or data-corruption defect remains open.
- No false universal-compatibility claim is made.

## 15. Cross-phase workstreams

These activities continue throughout development and are not separate phases.

### 15.1 Documentation

Keep architecture, C API, ROM setup, timing, media formats, compatibility, and developer workflow documentation current. Every new module must document its contract and tests.

### 15.2 Compatibility evidence

Maintain a table recording test name/software, source/provenance/license, machine profile, firmware fingerprints (when applicable), expected behavior, actual result, and known caveats.

### 15.3 Build reproducibility

Pin dependencies and toolchain expectations. Record Xcode, Swift, CMake, compiler, and SDK versions for release builds. Keep CMake and SwiftPM compiling the same C source set as strict C17.

### 15.4 Performance

Measure rather than assume. Track emulation speed, worker time, renderer frame drops, audio underruns, and memory. Do not sacrifice emulated cycles to hit a UI frame-rate target.

### 15.5 Legal and security

Do not distribute proprietary ROMs or games without rights. Treat all ROM/media/state files as untrusted data. Keep user data outside the app bundle and preserve it across upgrades.

## 16. Project-level release checklist

Checked on 2026-12-16 against version 0.6.9 on Apple silicon, the only claimed architecture; details are in [docs/release.md](docs/release.md). Still open: the audio path has not been checked by ear or across a device change and no physical gamepad has been tried; TAP and CRT are not supported; and there was no 1541 to describe then.

- [x] C core builds as strict C17 with CMake.
- [x] SwiftPM C target exposes the same C API/source set and is aligned with CMake.
- [x] Xcode app builds and runs on each claimed architecture.
- [x] All Unity and XCTest suites pass.
- [x] Sanitizers/static analysis/fuzzing have been run and results recorded.
- [x] App launches without ROMs and shows correct firmware setup guidance.
- [x] User ROM paths and SHA-256 metadata are correct.
- [x] BASIC boot tested with lawful user-supplied ROMs.
- [ ] Keyboard, joystick, video, and audio paths pass their acceptance tests.
- [ ] Supported PRG/D64/TAP/CRT operations are tested and documented.
- [x] Save-state validation and round-trip tests pass.
- [x] 1541 features are described according to actual drive-test evidence. (`docs/development.md`, `docs/compatibility.md`)
- [x] Clean shutdown stops worker/audio/frame leases and releases resources.
- [x] User data survives upgrades and is never stored inside the app bundle.
- [x] Third-party licenses are included.
- [x] No proprietary firmware or software is bundled without documented permission.
- [x] Release notes state tested macOS versions, architectures, and compatibility limitations.

## 17. Phase 11 — wxWidgets frontend

**Status (2026-12-26): not started.** Specification: SPECS.md §33. It depends on Phases 0 to 10 only through the public C API, and does not hold up macOS releases.

### Objective

A Linux and Windows application that behaves like the SwiftUI app, without changing how the core emulates.

### Steps

Each step ends in a working application and can be its own session.

| Step | Work | Gate |
|---|---|---|
| 11.1 Skeleton and picture | `frontends/wx/`, the `C64_BUILD_WX` option, pinned dependencies, data directory, ROM loading, worker thread, OpenGL picture | Boots to the BASIC screen on macOS and Linux; core builds with the option off are unchanged |
| 11.2 Timing and sound | Pacing port, miniaudio output, pause, reset, warp and speed | PAL and NTSC run at their rate; underruns measured over 10 minutes; ported pacing tests pass |
| 11.3 Keyboard | Raw key mapping per platform, both keyboard profiles, the user's own keys, RESTORE, focus loss | Ported keyboard and PETSCII tests pass; no stuck keys after switching windows |
| 11.4 Files and media | PRG, P00, D64, T64, drag and drop, recent files, drive, Media window, save states | A state saved by either app loads in the other; bad files are refused with a message |
| 11.5 Input devices and settings | Joystick ports, gamepad evaluation and support, paddles and mouse, on-screen keyboard, settings, firmware setup, screenshots | Settings written by one app are read by the other with no keys lost |
| 11.6 Debugger | Disassembly, registers, memory, breakpoints, watchpoints, stepping, editing, labels | The behaviors in `docs/debugger_use.md` work |
| 11.7 Windows and packaging | MSVC build, CI on Linux and Windows, packages, third-party notices | CI green on both; a clean machine can install and boot with user ROMs |

### Exit risks

- The two apps drift apart, because each feature is built twice. Port tests with behavior; when logic is pure and shared, consider moving it into a C library.
- MSVC support for C17 atomics is unproven for this core. Check it early in 11.1 if a Windows machine or CI is available.
- OpenGL is deprecated on macOS; it matters only for development there.
- `wxJoystick` may not be good enough.
