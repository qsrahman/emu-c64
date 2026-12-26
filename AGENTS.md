# Coding Agent Instructions — Emu C64

These instructions apply to every coding-agent session in this repository. Read `SPECS.md`, `PLAN.md`, and the requested phase in `PROMPTS.md` before making implementation changes. `SPECS.md` is the authoritative product and architecture contract; `PLAN.md` describes sequencing; `PROMPTS.md` contains phase execution tasks. If documents conflict, stop and report the inconsistency rather than silently choosing one.

## 1. Project mission and fixed architecture

Build a Commodore 64 emulator with:

- **ISO C17** for the entire emulation engine: machine, CPU, memory, PLA, VIC-II, SID, CIA, cartridges, IEC bus, datasette, 1541, media parsers, timing, and save-state serialization.
- **Swift + SwiftUI** for the native macOS application.
- **Metal + MetalKit** for presenting the VIC-II framebuffer and optional display shaders.
- **AVFoundation / AVAudioEngine** for audio-device output.
- **AppKit** for reliable keyboard event capture and native macOS integration.
- **GameController** for physical gamepad support.
- **CMake + Unity** for the independent C17 build and tests; **Xcode + the local Swift package `Packages/C64Core`** for the macOS app.

The current product target is macOS. Keep the C core portable so other frontends can be added later. The wxWidgets frontend for Linux and Windows is planned (`PLAN.md` Phase 11). Do not implement it, or any other frontend, unless specifically requested.

### Architectural prohibitions

- Do not use C++, Objective-C++, `.mm`, C++ wrappers, templates, exceptions, or the C++ runtime. The one exception is the wxWidgets frontend under `frontends/wx/` (`SPECS.md` §33), which is C++17.
- Do not add raylib, raygui, SDL, Dear ImGui, or rlImGui.
- Do not include Apple framework headers in the C core or link Apple frameworks to the C core target.
- Do not put C64 hardware behavior in Swift. Swift owns host integration and presentation only.
- Do not put window, audio-device, keyboard-polling, file-dialog, or application-data path logic in C.
- Do not call mutable C machine APIs from SwiftUI views or arbitrary tasks. All machine mutations go through `EmulatorController` and its serialized worker.
- Do not let the audio render callback block, allocate, log, dispatch synchronously, perform I/O, or touch UI state.
- Do not expose raw mutable C structs to Swift or persist raw C struct layouts.

## 2. Authority and phase discipline

1. `SPECS.md` is authoritative for behavior, architecture, interfaces, constraints, and acceptance criteria.
2. `PLAN.md` is authoritative for dependency order and milestone deliverables.
3. `PROMPTS.md` provides the current phase prompt and reusable audit prompts.
4. Implement only the explicitly requested phase. Do not start subsequent phases opportunistically.
5. Do not rewrite stable components or change architecture without identifying the reason, consequences, and affected documents.
6. If the current repository state differs from the documents, inspect and report the difference; do not assume either side is correct without evidence.
7. If a requirement cannot be completed, implement the safe subset, document the gap, and keep the repository buildable. Never claim completion falsely.

## 3. Required workflow

For every requested task:

1. Read the applicable requirements in `SPECS.md`, the phase in `PLAN.md`, and the exact prompt in `PROMPTS.md`.
2. Inspect the repository tree, git status, build configuration, current public APIs, tests, and existing implementation before editing.
3. Preserve unrelated user changes. Never reset, overwrite, or delete uncommitted work without explicit permission.
4. State a short implementation plan and any material assumptions.
5. Define or confirm interfaces and ownership before adding implementation. Prefer the smallest design that satisfies the spec.
6. Add/update tests with the behavior (test-driven development). Run focused tests first, then all relevant tests.
7. Build both applicable CMake and Xcode/SwiftPM paths when the changed code affects both. Do not claim one path works based only on the other.
8. Run formatting, static analysis, and sanitizers where configured and available.
9. Update documentation and phase checklists when implementation behavior changes.
10. Finish with the completion report specified below. Do not proceed to the next phase without an explicit request.

Do not spend time creating a speculative abstraction framework. Implement the specific module contract needed by the current phase and preserve a clear extension point for later accuracy work.

## 4. C17 core engineering rules

### Language and style

- Compile first-party C as strict ISO C17 with extensions disabled.
- Use `.c` and `.h` files. Keep public headers in `Packages/C64Core/Sources/C64Core/include/` and private headers in the relevant module directories.
- Use `<stdint.h>`, `<stdbool.h>`, `<stddef.h>`, and `<stdatomic.h>` when appropriate.
- Use `uint8_t`/`uint16_t`/`uint32_t`/`uint64_t` for hardware values and counters.
- Use `C64`-prefixed public type names, `c64_` public function names, and `snake_case` private identifiers.
- Prefer opaque public handles. Keep component implementation details private.
- Avoid compiler extensions, C bitfields, packed structs, and aliasing violations.
- Use masks/shifts for hardware registers. Use `_Static_assert` for assumptions that need compile-time checks.

### Ownership and errors

- Every owning `create` has a matching `destroy`; every `init` has a matching `shutdown`.
- Document ownership, borrowed-pointer lifetime, buffer capacity, and thread-safety on public API functions.
- Return explicit result/status values and fill bounded error details for recoverable failures.
- Handle partial initialization safely. A failed creation must leave the output handle null.
- Check allocation results, file/buffer lengths, integer overflow, array bounds, and all external data before access.
- Do not use process termination or `longjmp` for ordinary error handling.
- Keep the C core filesystem-independent: the Swift app reads files and passes bytes/configuration into C. The C core copies all bytes it retains.

### Emulation performance and determinism

- Keep allocation, file access, formatted logging, and unbounded work out of cycle-sensitive paths.
- Use preallocated memory for video frames, audio ring buffers, and common hardware state.
- Emulation time is master-cycle based. Never derive chip timing from UI frame rate or audio callback frequency.
- Same initial machine state and ordered inputs must produce repeatable emulation results where the selected accuracy model permits determinism.
- Do not describe an instruction-at-once or frame-only implementation as cycle accurate.
- CPU/VIC-II arbitration must eventually be representable at bus-cycle/micro-operation granularity.

### C concurrency

- Treat `C64Machine` as single-owner mutable state. The emulator worker is the only writer.
- Only explicitly documented concurrent APIs may be called from other threads (initially audio ring read and video frame acquire/release, plus immutable/copy snapshot operations if specified).
- Use a bounded SPSC ring for audio and a bounded leased frame exchange for video. No unbounded queues in hot paths.
- Define producer/consumer roles and atomic memory ordering in comments and tests.
- If a feature needs a mutex, do not put it in cycle or audio callback paths. Explain and test the synchronization boundary.

## 5. Swift/macOS frontend engineering rules

- Use SwiftUI for app scenes, menus, toolbars, settings, and utility windows.
- Keep UI state in observable application models/controllers; keep view bodies declarative.
- Use `@MainActor` for UI-facing state and view updates.
- The `EmulatorController` owns machine lifecycle and serializes every mutating C API call through its worker.
- SwiftUI views must call typed controller methods/commands, not imported C functions directly.
- Keep the C bridge narrow. Translate C enums/results into Swift domain types and preserve C error details.
- Treat every imported pointer as borrowed until proven otherwise. Pair frame acquire/release exactly once, including error/early-return paths.
- Use `NSViewRepresentable` to host the Metal-backed display and any custom keyboard view. Do not use SwiftUI redraw cadence to generate emulator frames.
- The Metal renderer copies a leased completed frame into renderer-owned upload memory before releasing the lease. Metal resources remain on the frontend side.
- Capture keyboard events with AppKit (`keyDown`, `keyUp`, modifier changes) and map them to abstract C64 key IDs. Release pressed keys on focus loss/deactivation.
- Use GameController APIs for gamepad discovery and input; never pass framework-specific controller objects to C.
- Use Foundation for path resolution and file I/O. The C core receives validated byte buffers rather than URLs or paths.
- Use Swift `Codable` for versioned frontend configuration and CryptoKit for SHA-256 ROM fingerprints.
- Use XCTest for Swift services/bridge/UI tests.

### Audio callback constraints

The AVFoundation render callback must be bounded, non-blocking, allocation-free, and independent of UI/application actors. It may only read from the C SPSC audio buffer, fill missing samples with silence, apply preconfigured lightweight gain if needed, and update lock-free counters. No logging, file I/O, dispatch, locks that can block, memory allocation, or UI access.

## 6. Firmware, data directories, and media

The macOS application data directory is:

`~/Library/Application Support/emu-c64/`

Resolve it using Foundation's Application Support directory APIs. An optional `EMU_C64_HOME` must be an absolute path; invalid or relative overrides produce a diagnostic and fall back to the platform default. Phase 0 must record whether the app is sandboxed: a sandboxed build may resolve Application Support inside its container and cannot assume arbitrary absolute paths are accessible without explicit security-scoped access.

Create this directory tree idempotently:

```text
emu-c64/
├── config.json
├── roms/
│   ├── c64/basic.rom
│   ├── c64/kernal.rom
│   ├── c64/chargen.rom
│   └── drive1541/1541.rom
├── media/
├── states/
├── screenshots/
└── logs/
```

- BASIC ROM: 8 KiB; KERNAL ROM: 8 KiB; character ROM: 4 KiB.
- 1541 ROM size is profile-dependent and must be validated against the selected drive firmware profile.
- Default ROM root is `<application-data-directory>/roms`.
- `paths.rom_directory` defaults to `roms`; relative ROM root resolves against app data directory.
- Per-ROM relative overrides resolve against the ROM root; absolute overrides are used as supplied.
- Never search the current working directory, bundle, or entire filesystem implicitly.
- Never create placeholder ROMs, download firmware, modify user ROMs, or bundle copyrighted ROMs without documented permission.
- Verify size and SHA-256 in Swift. A valid-size unknown hash may be accepted as unrecognized, not assigned a guessed revision.
- Firmware Manager must show role, resolved path, actual/expected size, SHA-256, recognized revision if known, and status.
- App starts without firmware and gives actionable missing-ROM diagnostics. Only operations requiring that firmware are blocked.
- Host-side D64 parsing does not require the 1541 firmware.
- Media and save-state files are untrusted input and must be length-checked before parsing.

## 7. Build and test expectations

- CMake builds a C-only `c64_core` target and Unity-based tests.
- The local Swift package `Packages/C64Core` exposes the same C source to the Xcode app. Keep the source list and C17 flags aligned. Add a verification script/check for drift.
- Xcode builds the SwiftUI app and XCTest targets.
- Never add Unity to the shipped app.
- Pin all third-party dependency revisions and document licenses.
- Do not claim a build/test command passed unless it was actually run and its exit status checked.
- Do not silence compiler warnings, remove tests, skip failures, or add broad suppressions merely to get a green build.
- Do not fabricate ROMs, test assets, expected CPU traces, screenshots, or compatibility results.
- Prefer synthetic fixtures. Document provenance and license for any external test ROM/image.

## 8. Documentation and change hygiene

- Keep `SPECS.md`, `PLAN.md`, and `PROMPTS.md` synchronized when an architecture or phase definition changes.
- Update `docs/architecture.md`, `docs/c-api.md`, `docs/roms.md`, `docs/timing.md`, `docs/media-formats.md`, and `docs/compatibility.md` when relevant.
- Document non-obvious hardware behavior, timing assumptions, bus sequences, ownership, pointer lifetime, and concurrency semantics.
- Keep diffs focused; avoid unrelated refactors and unnecessary abstractions.
- Do not add generated build outputs, user ROMs, user media, save states, or app data to version control.

## 9. Required completion report

At the end of every phase/task, report:

1. What was implemented.
2. Important files/modules added or changed.
3. Key design decisions and assumptions.
4. Exact build, test, formatting, and static-analysis commands executed and their actual results.
5. Tests added and behaviors covered.
6. Any C API, threading, memory ownership, or data-path changes.
7. Known limitations, deferred items, and remaining risks.
8. Requirement-by-requirement checklist against the phase acceptance criteria in `SPECS.md` and `PLAN.md`.
9. Whether the repository is ready for the next phase.

Do not claim a phase is complete if an acceptance criterion is unmet. Identify the missing work precisely and leave the repository buildable/testable whenever possible.
