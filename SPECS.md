# Commodore 64 Desktop Emulator — Technical Specification

**Project name:** Emu C64 (working name)
**Document status:** Definitive project baseline
**Current application platform:** macOS
**Frontend:** Swift + SwiftUI
**Emulation engine:** ISO C17
**Graphics:** Metal + MetalKit
**Audio:** AVFoundation / AVAudioEngine
**Host input:** AppKit + GameController
**C core build and tests:** CMake + Unity
**macOS application build:** Xcode + a local Swift package exposing the C17 core

---

## 1. Purpose

This document specifies a native macOS desktop application that emulates a Commodore 64 computer. The hardware emulation engine must be implemented from scratch in ISO C17. The desktop application must be implemented in Swift using SwiftUI and native Apple frameworks.

The project has two deliberately separate parts:

1. **C17 emulation core:** A portable library implementing the C64 machine, hardware devices, timing, media parsing, and state serialization.
2. **SwiftUI macOS frontend:** A native application responsible for windows, menus, settings, file selection, input capture, video presentation, audio-device integration, and debugger presentation.

The Swift frontend must not reimplement C64 hardware. The C core must not depend on Swift, SwiftUI, AppKit, Metal, AVFoundation, Foundation, or any other Apple framework.

The emulator will reproduce the principal C64 hardware: MOS 6510 CPU, memory and PLA banking, VIC-II video controller, SID sound chip, two CIA interface adapters, keyboard and joystick interfaces, cartridges, and common media peripherals. The 1541 disk drive will be developed as a separate emulated computer subsystem.

The initial product is a macOS application. The C17 core must remain portable so that additional frontends can be developed later, but Windows and Linux frontends are not part of the initial deliverable. A second frontend, using wxWidgets, is specified in §33 and built after the initial release.

## 2. Product goals

### 2.1 Goals

- Boot a configured C64 into its original BASIC environment using user-supplied firmware ROMs.
- Execute BASIC programs and machine-code programs.
- Load PRG files and support common C64 media images.
- Render C64 video modes, borders, sprites, and raster effects.
- Generate SID audio continuously with stable timing.
- Translate macOS keyboard and game-controller input into C64 input signals.
- Support PAL and NTSC machine configurations.
- Support save states and persistent settings.
- Provide useful debugging and diagnostic tools.
- Present a polished, native macOS application with standard menus, settings, file panels, keyboard shortcuts, and window behavior.
- Keep the C17 core independent of the desktop framework and operating system.
- Make hardware components independently testable.
- Allow accuracy to improve without replacing the application architecture.

### 2.2 Non-goals for the initial release

The initial release is not required to provide:

- Perfect analog reproduction of every SID revision.
- Cycle-exact behavior for every undocumented VIC-II or cartridge edge case.
- Full emulation of every third-party expansion device.
- Network play, online services, achievements, or cloud synchronization.
- A BASIC editor or development IDE for writing C64 programs.
- A Windows or Linux graphical frontend (§33 adds one afterwards).
- Bundled copyrighted Commodore ROM images or commercial games.
- A compatibility claim broader than the test evidence supports.

These may be considered later, but must not compromise the core architecture.

## 3. Scope and compatibility levels

### 3.1 Functional baseline

The functional baseline must boot BASIC, run simple programs, accept keyboard input, render common video modes, generate basic SID sound, and load PRG programs. This level prioritizes functional correctness and a maintainable implementation.

### 3.2 Timing-aware compatibility

The next level must model CPU bus cycles, VIC-II raster timing, badlines, sprite DMA, bus arbitration, CIA timer behavior, and raster interrupts. This is the minimum target for meaningful compatibility with many games and demos.

### 3.3 High-accuracy compatibility

The advanced level should improve undocumented chip behavior, VIC-II edge cases, SID analog characteristics, cartridge bus behavior, and 1541 drive timing. Compatibility claims must be supported by tests rather than assumptions.

The implementation must not label a functional or frame-based implementation as cycle-accurate.

## 4. Technology decisions

| Area | Decision | Responsibility |
|---|---|---|
| Emulator language | ISO C17 | All CPU, memory, chips, peripherals, machine timing, media parsing, and state serialization. |
| macOS application language | Swift | Frontend orchestration, application services, and bridge to the C API. |
| UI | SwiftUI | Windows, menus, toolbars, settings, panels, and debugger UI. |
| Native view integration | AppKit + `NSViewRepresentable` | Keyboard-focusable display view and hosting `MTKView`. |
| Video | Metal + MetalKit | Upload and present C64 frames; optional CRT shaders. |
| Audio | AVFoundation / AVAudioEngine | Device output; `AVAudioSourceNode` consumes the core audio ring buffer. |
| Game controllers | GameController | USB/Bluetooth controller discovery and input. |
| C core build | CMake 3.21+ | C17 static library and native C test executable. |
| macOS app build | Xcode | SwiftUI app target consuming the local `C64Core` Swift package. |
| C-to-Swift integration | Clang module / SwiftPM C target | Import the public C API directly; no C++ or Objective-C++ wrapper. |
| C tests | Unity | Unit, component, and integration tests for the C core. |
| Swift tests | XCTest | Frontend, bridge, path/configuration, and application-service tests. |
| C logging | Small project-local C logger / diagnostic callback | Core diagnostics without Apple framework dependencies. |
| Swift logging | `Logger` from OSLog | Frontend and platform diagnostics. |
| Configuration | Swift `Codable` + JSON | User preferences and frontend configuration. |
| ROM fingerprinting | CryptoKit SHA-256 | Firmware identity in the macOS application layer. |
| Formatting/static analysis | clang-format, Clang Static Analyzer, cppcheck | C quality checks; SwiftFormat/SwiftLint may be adopted if pinned and configured. |

### 4.1 Language and dependency rules

- All first-party emulator and hardware implementation files must be ISO C17 (`.c` and `.h`).
- First-party macOS frontend files must be Swift (`.swift`) and Metal shader files (`.metal`).
- Do not introduce C++, Objective-C++, `.mm` files, C++ wrappers, templates, exceptions, the C++ standard library, or a C++ runtime. The one exception is the wxWidgets frontend under `frontends/wx/` (§33).
- Objective-C source files are not required. Swift may import and use Apple frameworks such as AppKit through their Swift interfaces.
- Do not add raylib, raygui, SDL, Dear ImGui, or rlImGui. They are not part of this architecture.
- The C core must not import or link Apple frameworks. Its public headers must be valid C and consumable by Swift's Clang importer.
- The C core must not perform host file selection, window management, audio-device access, input polling, or application-data path discovery.
- CMake builds the C core and Unity tests. The macOS Xcode target consumes the same C core source through the local Swift package at `Packages/C64Core`.
- The CMake and SwiftPM target source lists and C17 compiler settings must remain equivalent. Add a CI check or documented verification so the two build paths do not silently diverge.
- Pin all third-party dependencies to a tag or commit. Do not use floating `main` or `master` revisions.
- Prefer system frameworks for frontend facilities. Avoid unnecessary Swift package dependencies.
- The only initial required third-party runtime dependency should be the minimum set needed by the C core. Unity is test-only and must not be linked into the app.

### 4.2 C17 implementation conventions

- Use `<stdint.h>`, `<stdbool.h>`, `<stddef.h>`, and `<stdatomic.h>` where appropriate.
- Use explicit-width types for emulated registers and addresses, for example `uint8_t`, `uint16_t`, and `uint64_t`.
- Represent components with C structs and functions. Prefer opaque structs in public headers where callers do not need component layout.
- Use a consistent `c64_` prefix for public functions; use `C64`-prefixed typedef names for public types and `snake_case` for functions and variables.
- Define explicit `create`/`destroy` or `init`/`shutdown` pairs. Document which function owns and frees each allocation.
- Return a documented result enum or status code for failure. Use output parameters and error-detail structures where useful. Do not use `setjmp`/`longjmp` as routine error handling.
- Use function pointers with an explicit user-data pointer for callbacks where inversion of control is necessary. Prefer direct function calls for stable internal hardware relationships.
- Use fixed-size arrays and preallocated buffers in cycle-sensitive paths. Keep allocation and deallocation out of normal hardware clocking.
- Avoid compiler-specific language extensions, packed structs, and C bitfields for emulated hardware registers. Use masks and shifts instead.
- Use `_Static_assert` for compile-time size assumptions. Never depend on native struct padding or layout for media formats or save states.
- Check allocation results and integer-overflow conditions before allocating or indexing buffers. Keep cleanup paths explicit and release partially acquired resources on every failure path.
- Use C17 atomics for bounded producer/consumer buffers only where the target compiler supports them; isolate synchronization and verify memory ordering. Do not assume a C core object is generally thread-safe merely because one output queue is atomic.

### 4.3 Swift and SwiftUI conventions

- SwiftUI owns application presentation and UI state. Keep view structs declarative and move emulator lifecycle behavior into observable controller/model types.
- Use `@MainActor` for UI-facing models and view updates. Do not run emulation or audio production on the main actor.
- Keep the C API surface narrow and C-compatible. Use opaque C machine handles and fixed-width C value types.
- Do not expose C internal structs, pointers, or mutable hardware state directly to SwiftUI views.
- Keep C pointer lifetimes explicit. Swift must copy or consume borrowed data only within the documented lifetime and release frame leases on every exit path.
- Avoid force-unwrapping imported C pointers or assuming C functions cannot fail.
- Use structured error types in Swift and preserve actionable C error messages.
- File selection and filesystem access belong in Swift/Foundation. Pass validated bytes and configuration values to the C core.
- Do not access C machine state concurrently from arbitrary Swift tasks. All mutating machine operations must be serialized through the emulator controller/worker.
- Real-time audio callbacks must not use actors, dispatch synchronously, allocate, perform file I/O, log, or wait on contended locks.

### 4.4 Platform baseline

- Current product target: macOS only.
- Build for Apple Silicon (`arm64`) only. Intel Macs are not supported. The exact deployment target must be selected and documented in Phase 0; do not silently increase it later.
- Use the current supported Xcode toolchain at implementation time and record its version in developer documentation.
- The C core should remain portable C17 and should not use Apple-specific facilities. Additional frontends for Windows/Linux are future work.

## 5. High-level architecture

```text
+---------------------------------------------------------------------+
|                         macOS Application                           |
|                         SwiftUI / AppKit                             |
|  Main window | Menus | Settings | ROM manager | Media | Debugger     |
+-------------------------------+-------------------------------------+
                                |
+-------------------------------v-------------------------------------+
|                    Swift Application Services                        |
|  AppModel | EmulatorController | Preferences | ROM/media file I/O     |
|  Emulator worker | Input mapping | Commands | Save-state file I/O    |
+-------------+----------------------+----------------+----------------+
              |                      |                |
+-------------v---------+ +----------v---------+ +----v----------------+
| Metal / MetalKit      | | AVFoundation       | | AppKit / GameController |
| Frame upload/render   | | Audio output       | | Keyboard / gamepad      |
+-----------------------+ +--------------------+ +-----------------------+
              \                      |                /
               \_____________________|_______________/
                                     |
+-----------------------------------v---------------------------------+
|                   C17 C64 Emulation Core                            |
| Machine | Master clock | Scheduler | Bus | PLA | CPU 6510             |
| VIC-II | SID | CIA 1 | CIA 2 | Cartridge | IEC | 1541 | Datasette      |
| Media parsers | Input matrix | Audio ring | Video frame exchange    |
| Save-state serializer | Diagnostics                               |
+---------------------------------------------------------------------+
```

### 5.1 Ownership boundaries

**Swift application owns:**

- App lifecycle, menus, windows, settings, and UI state.
- Resolving per-user paths and reading/writing files.
- ROM selection, validation, and SHA-256 fingerprinting.
- Loading media bytes and passing them to the C core.
- Writing serialized state bytes to disk and reading them back.
- Keyboard/gamepad event capture and mapping configuration.
- The emulation worker thread/queue and host-time pacing.
- Metal resources and display presentation.
- AVAudioEngine and the audio render callback.

**C core owns:**

- All emulated hardware state.
- CPU, memory, bus, PLA, chip registers, timers, raster state, and peripheral timing.
- Media-format interpretation after receiving the media bytes.
- Deterministic state serialization/deserialization.
- Video frame generation and bounded frame publication.
- SID sample generation and bounded audio publication.
- Machine-side handling of abstract keyboard/joystick transitions.

The core may publish immutable or leased output snapshots:

- A completed video frame with dimensions, stride, pixel format, and sequence number.
- Generated PCM samples through a bounded single-producer/single-consumer ring buffer.
- A machine status/debugger snapshot copied into caller-provided storage.
- Structured diagnostic events or errors.

The Swift application may submit:

- Key down/up transitions and joystick pin states.
- Reset, power, pause, and resume commands.
- Firmware bytes and ROM identity metadata.
- PRG, disk, tape, and cartridge image bytes.
- Save/load-state byte buffers.
- Debugger commands and configuration values.

No SwiftUI object, `MTLTexture`, `MTKView`, `AVAudioEngine`, `URL`, `Data`, `NSWindow`, or Apple framework type may enter the C core or a serialized machine state.

### 5.2 Threading and access policy

- SwiftUI view updates and application model changes run on the main actor.
- A dedicated emulator worker owns all mutating access to `C64Machine` and advances emulation in bounded chunks.
- UI commands are posted to a serialized command queue and applied by the worker at a safe machine boundary.
- The AVAudioEngine render callback is the only concurrent consumer of the C audio ring buffer. It must use a bounded, non-blocking read operation.
- The Metal render path acquires a completed frame lease, copies/uploads its pixel data, and releases the lease promptly.
- Debugger/status views consume copied snapshots; they do not inspect mutable machine structs.
- The core is not generally thread-safe. Only the APIs explicitly documented as producer/consumer operations may be called concurrently with the emulator worker.
- Shutdown must stop the worker, stop audio callbacks, release frame leases, destroy the C machine, and then release frontend resources in a safe order.

### 5.3 Core design constraints

- Hardware components expose explicit register, clock, reset, and state interfaces.
- Components must not reach into unrelated components through global variables.
- Shared bus access is explicit and testable.
- No allocation, file I/O, formatted logging, or other unbounded work should occur in a normal per-cycle hot path.
- Expensive operations such as loading media and serializing states occur at a safe machine boundary.
- Use fixed-size arrays and preallocated buffers for the common execution path.
- Use explicit integer-width types for emulated registers and addresses.
- Avoid host-dependent bitfields for emulated hardware registers.

## 6. Core abstractions and C API

The C API is the only supported boundary between Swift and the emulator. Exact names may evolve during implementation, but ownership and responsibilities must remain stable.

### 6.1 Core types

- `C64Byte`: `uint8_t` value.
- `C64Word`: `uint16_t` value.
- `C64Cycle`: `uint64_t` monotonically increasing master-cycle counter.
- `C64MachineModel`: machine profile, PAL/NTSC standard, VIC-II revision, SID revision, and memory/ROM configuration.
- `C64MachineInput`: abstract key/joystick transition.
- `C64VideoFrameView`: borrowed immutable pixel pointer, dimensions, stride, pixel format, frame sequence, and opaque lease token.
- `C64MachineSnapshot`: copied status and debugger-safe information; contains no internal pointers.
- `C64Result` and `C64Error`: explicit status and bounded error detail.

### 6.2 API responsibilities

The public API must include operations equivalent to:

- `c64_machine_create(config, out_machine, error)` and `c64_machine_destroy(machine)`.
- `c64_machine_load_firmware(machine, role, bytes, length, sha256, error)`.
- `c64_machine_power_on(machine, error)`, `c64_machine_power_off(machine)`, and `c64_machine_reset(machine, kind)`.
- `c64_machine_run_cycles(machine, count, error)`.
- `c64_machine_set_key(machine, key_id, pressed)` and `c64_machine_set_joystick(machine, port, pin_state)`.
- `c64_machine_mount_media(machine, media_type, bytes, length, metadata, error)` and corresponding eject/unmount operations.
- `c64_machine_acquire_video_frame(machine, out_view)` and `c64_machine_release_video_frame(machine, view)`.
- `c64_machine_read_audio_samples(machine, destination, sample_count)`.
- `c64_machine_get_snapshot(machine, destination, destination_size)`.
- `c64_machine_serialize_state(machine, output, capacity, required_size, error)` and `c64_machine_deserialize_state(machine, input, length, error)`.
- Debugger operations for breakpoints, stepping, register snapshots, and memory inspection.

These examples describe the contract, not a requirement to freeze every signature before implementation. The public API must remain C-only, versionable, and documented.

### 6.3 Ownership and error handling

- Public module headers should expose opaque handles where practical, for example `typedef struct C64Machine C64Machine;`.
- A `create` function owns allocations it performs and must have a matching `destroy` function. A failed creation must leave the output pointer null.
- Document whether pointers are owned, borrowed, or valid only until the next call. Document buffer lengths alongside pointers to variable-sized data.
- Define a result enum and error structure for recoverable failures. Error details must not require heap allocation in hardware hot paths.
- The core must copy firmware and media data it needs to retain; it must not retain pointers into a temporary Swift `Data` buffer.
- The frame view is a lease. The caller must release it exactly once. The pointer is valid only until release. If no free frame buffer is available, the producer may drop publication of that frame but must never block the emulation clock.
- The audio read operation must be bounded and non-blocking. If insufficient samples are available, it must fill the remainder with silence and increment an underrun counter.
- The serialize API must support a size-query call followed by a caller-allocated output buffer, or an equivalent explicit allocator contract. Never serialize raw C struct layouts.
- A failed initialization or load operation must leave the machine in a documented, safely destructible state.

### 6.4 Filesystem boundary

The C core must not resolve application data paths or read ROM/media files from disk. The Swift application uses Foundation to load bytes and pass them through the C API. The C core parses the supplied byte buffers and copies retained content into emulator-owned memory. This boundary keeps the core portable and makes media parsers and firmware validation independently testable.

## 7. Machine timing and scheduling

Timing is a foundational architectural requirement. The C core must use a deterministic master-cycle model.

### 7.1 Video standards

The initial machine profiles must include at least:

| Profile | VIC-II family | Raster lines/frame | Cycles/line | Nominal CPU/master clock |
|---|---|---:|---:|---:|
| PAL C64 | PAL 6569 family | 312 | 63 | 985,248 Hz |
| NTSC C64 | NTSC 6567 family | 263 | 65 | approximately 1,022,727 Hz |

These are nominal profiles. Exact chip revisions can differ. Timing constants must be data-driven by machine model rather than scattered through device implementations.

### 7.2 Master-cycle scheduler

- Maintain a monotonically increasing machine cycle counter.
- Advance the VIC-II at the correct raster-cycle cadence.
- Advance CIA timers and other clocked hardware according to their documented clock relationships.
- Advance the SID oscillator/envelope/filter model using the appropriate chip clock relationship.
- Coordinate CPU bus cycles with VIC-II memory fetches and DMA.
- Use an integer or rational phase accumulator for conversion between master cycles and audio sample production.
- Ensure that identical inputs and initial state produce identical emulated results when host timing and audio-device scheduling are excluded.

### 7.3 CPU/VIC-II arbitration

The VIC-II is driven from the start by a per-cycle sequencer: a table per chip model giving what the
chip does in each half of every cycle of a raster line. Do not build a line or frame renderer to be
replaced later. The CPU has an RDY input that several sources can hold, and it stalls on reads while
RDY is low. IRQ and NMI are likewise tracked per source and combined by the CPU, so that no caller
has to merge them.

The timing-aware implementation must model the VIC-II's access to shared memory and its effect on CPU execution. The scheduler must represent relevant BA/AEC behavior, badline fetches, sprite DMA, and stolen CPU cycles.

A design in which the CPU runs one whole instruction and the VIC-II is updated afterward is not acceptable for the timing-aware compatibility level. Implement the CPU as a bus-cycle/micro-operation state machine, or use another demonstrably equivalent approach that permits VIC-II arbitration at the required granularity.

CPU reads and writes must follow actual bus-grant rules; do not assume every CPU cycle can be paused identically. Arbitration behavior must be covered by tests and documented.

### 7.4 Host pacing

- The Swift emulator worker uses a monotonic host clock to calculate elapsed wall time.
- Accumulate the corresponding number of emulated master cycles using a fixed-point or rational accumulator.
- Apply a configurable maximum catch-up budget to avoid an unbounded spiral after a debugger pause or host stall.
- Report when the emulator cannot sustain real-time execution.
- Do not silently skip emulated cycles to maintain a UI frame rate.
- Provide an optional warp/fast-forward mode that intentionally runs without real-time throttling.
- The host pacing loop must not use SwiftUI animation timing as the source of emulated time.

---

## 8. CPU: MOS 6510

### 8.1 Responsibilities

Implement the C64's 6510 processor, including its 6502-compatible instruction execution and integrated processor I/O port.

### 8.2 Registers

- A: accumulator, 8-bit.
- X: X index register, 8-bit.
- Y: Y index register, 8-bit.
- PC: program counter, 16-bit.
- SP: stack pointer, 8-bit, addressing `$0100-$01FF`.
- P: processor status flags.

### 8.3 Required behavior

- All official NMOS 6502/6510 instructions.
- All official addressing modes.
- Correct flag updates and stack behavior.
- Reset, IRQ, and NMI handling.
- Decimal-mode arithmetic behavior of the NMOS processor.
- Page-crossing and branch cycle penalties.
- Correct read/write bus sequences for timing-sensitive operations.
- 6510 processor port registers at `$0000` and `$0001`, including data-direction behavior and external pin inputs needed for memory configuration.
- Instruction boundary and bus-cycle debugger support.

### 8.4 Illegal opcodes

Common undocumented NMOS opcodes should be implemented as a compatibility enhancement. The emulator must define deterministic behavior for all 256 opcode values; unsupported or unstable opcodes must not cause host undefined behavior. The compatibility profile must state which undocumented opcodes are fully modeled, approximate, or intentionally treated as deterministic NOP-like behavior.

### 8.5 CPU testing

- Unit tests for every official opcode and addressing mode.
- Tests for flags, decimal mode, stack, branches, page crossings, and interrupts.
- A 6502 functional test ROM or equivalent instruction test suite, with provenance/license documented.
- Instruction trace comparison against known expected traces.
- Tests for 6510 processor-port and memory-banking interaction.

## 9. Memory subsystem, system bus, and PLA

### 9.1 Memory resources

The base C64 machine must model:

- 64 KiB main RAM.
- 1 KiB color RAM, with four-bit color values.
- 8 KiB BASIC ROM.
- 8 KiB KERNAL ROM.
- 4 KiB character ROM.
- Memory-mapped I/O.
- The 6510 internal processor port.
- Cartridge ROM/RAM and control lines when a cartridge is present.

ROM images are supplied by the Swift application after path resolution and validation. The core copies accepted bytes into emulator-owned memory.

### 9.2 Memory map overview

The 16-bit CPU address space is dynamically mapped. This table is an overview, not a replacement for PLA logic.

| CPU address | Typical mapping | Notes |
|---|---|---|
| `$0000-$0001` | 6510 processor port | DDR and port data. |
| `$0002-$00FF` | RAM | Zero page and normal RAM. |
| `$0100-$01FF` | RAM | CPU stack page. |
| `$0200-$9FFF` | RAM / cartridge areas | Cartridge mappings can alter some ranges. |
| `$A000-$BFFF` | BASIC ROM or RAM / cartridge ROMH | Depends on processor-port and cartridge mode. |
| `$C000-$CFFF` | RAM or cartridge mapping | Depends on cartridge configuration. |
| `$D000-$DFFF` | I/O, character ROM, cartridge I/O, or RAM | Controlled by PLA inputs and processor-port bits. |
| `$E000-$FFFF` | KERNAL ROM or RAM / cartridge ROMH | Depends on banking and cartridge mode. |

The PLA implementation must evaluate relevant processor-port bits and cartridge line states. It must not hard-code BASIC, KERNAL, and I/O overlays as permanently visible.

### 9.3 I/O decoding

| Address range | Device |
|---|---|
| `$D000-$D3FF` | VIC-II registers (mirrored) |
| `$D400-$D7FF` | SID registers (mirrored) |
| `$D800-$DBFF` | Color RAM |
| `$DC00-$DC0F` | CIA 1 |
| `$DD00-$DD0F` | CIA 2 |
| `$DE00-$DEFF` | Cartridge I/O 1, where supported |
| `$DF00-$DFFF` | Cartridge I/O 2, where supported |

Register mirroring and readback behavior must follow the relevant hardware model. Unmapped or partially driven bus reads must use a documented open-bus policy, not arbitrary zero values.

Once the VIC-II fetches memory, an undriven read returns the last byte it fetched in the first half
of the cycle, not the CPU's last byte.

### 9.4 VIC-II memory view

VIC-II memory access is not identical to CPU memory access. The VIC-II uses a 16 KiB bank selected through CIA 2 port A, with screen, character, bitmap, and sprite data locations selected by VIC-II registers and memory-layout rules. Provide a VIC-II-specific memory access path that honors the selected bank and visibility rules.

### 9.5 Memory tests

- Every supported PLA banking combination.
- BASIC/KERNAL/character ROM visibility.
- I/O versus character-ROM versus RAM visibility at `$D000-$DFFF`.
- Cartridge mapping combinations.
- Color RAM nibble behavior.
- I/O mirror behavior.
- CPU and VIC-II memory-view differences.
- Open-bus behavior for documented cases.

## 10. VIC-II video controller

### 10.1 Responsibilities

The VIC-II produces the C64 raster display and generates video-related interrupts and DMA requests. It must be modeled as a clocked hardware component, not as a post-processing renderer that simply reads screen memory once per frame.

### 10.2 Display capabilities

Required features:

- 40-column by 25-row character display.
- Standard character mode.
- Multicolor character mode.
- High-resolution bitmap mode.
- Multicolor bitmap mode.
- Extended-color text mode.
- Eight hardware sprites.
- Sprite X/Y positioning and priority.
- Sprite X/Y expansion.
- Multicolor sprites.
- Sprite-to-sprite and sprite-to-background collision detection.
- Foreground/background priority behavior.
- Border and background colors.
- Horizontal and vertical scrolling.
- Raster counter and raster interrupts.
- Video matrix and character fetches.
- Badline behavior and sprite DMA.
- PAL/NTSC raster geometry and timing profiles.

### 10.3 Video output contract

The VIC-II publishes completed raster frames through the C core frame-exchange API. The core output format must not depend on Metal or Swift types. Use a documented packed RGBA8 or BGRA8 format with explicit width, height, stride, visible-area metadata, and frame sequence.

The exact output geometry is selected by the VIC-II model and display configuration. Preserve border pixels when enabled. Do not assume the macOS view dimensions equal the emulated raster dimensions.

The core must use preallocated frame buffers. Prefer a bounded triple-buffer or equivalent lease-based exchange. The producer must not block the emulation clock waiting for the renderer. If all frame slots are leased, it may drop publication of a frame while continuing emulation.

### 10.4 Raster pipeline

- Track raster line and cycle position.
- Perform memory fetches at the correct raster positions for the selected accuracy level.
- Update video register state at the correct point in the raster pipeline.
- Implement raster compare interrupts.
- Implement sprite DMA and relevant CPU stalls.
- Preserve mid-frame register changes so software using raster effects can display correctly.
- Model collision flags and their read/clear behavior.

Mid-line effects such as delayed register changes and the border flip-flops are part of the
sequencer's state, not corrections applied after a line is drawn.

### 10.5 Color palette

- Provide a configurable 16-color palette.
- Separate the logical C64 palette from frontend display transformations.
- Allow palette preset selection in the UI.
- Palette selection must not change emulated collision or priority calculations.
- Document that exact analog color reproduction varies by VIC-II revision, display, and palette model.

### 10.6 Video tests

Use deterministic test programs or generated memory/register fixtures to validate every display mode, sprite behavior, raster interrupts, scrolling, collision flags, and selected timing cases. Capture deterministic frame outputs for regression testing where timing and palette settings are fixed.

## 11. SID sound interface device

### 11.1 Responsibilities

Implement a digital SID model for MOS 6581 and MOS 8580 families. Synthesis must be driven by emulated chip time, not host frame rate or AVAudioEngine callback cadence.

### 11.2 Required features

- Three independent voices.
- Triangle, sawtooth, pulse, and noise waveforms.
- Combined waveform behavior to the extent supported by the selected accuracy level.
- Frequency and pulse-width registers.
- ADSR envelope generators for each voice.
- Gate, sync, and ring modulation controls.
- Oscillator phase and noise shift-register state.
- Global volume register.
- Programmable filter with cutoff, resonance, and routing controls.
- Voice mute controls for debugging/listening.
- 6581 and 8580 model selection.

### 11.3 Accuracy levels

The first implementation may use a stable digital approximation for waveforms, envelope behavior, and filtering. Later work may improve nonlinear DAC behavior, combined waveforms, filter curves, leakage, and chip-specific characteristics.

The selected SID model must be explicit machine configuration. A setting must not imply cycle-perfect or analog-perfect behavior unless supported by tests.

### 11.4 Audio sample generation

- Generate samples from SID state using a phase accumulator tied to emulated cycles.
- Support at least 44.1 kHz and 48 kHz output; allow other common rates if practical.
- Use signed 16-bit PCM initially; float PCM may be used internally.
- Support mono and stereo output. The base C64 SID is mono; stereo output may duplicate the mono signal but must not claim native stereo SID hardware.
- Use a low-pass or reconstruction stage where appropriate to reduce aliasing.
- Keep sample generation deterministic for a fixed machine state and sample-rate configuration.
- Prevent allocations and blocking operations in the SID clock/sample path.

## 12. CIA 1 and CIA 2

The C64 contains two MOS 6526 Complex Interface Adapter devices.

### 12.1 Required functionality

Each CIA must implement:

- Port A and Port B data registers.
- Data direction registers.
- Timer A and Timer B.
- Timer start/stop and operating modes.
- Interrupt control and interrupt status.
- Time-of-day clock behavior to the selected accuracy level.
- Timer start, reload and underflow delays modelled as explicit pipeline stages, not as a plain countdown.
- Serial shift register behavior.
- Port input/output pin resolution.
- Register read/write semantics.

### 12.2 CIA 1

CIA 1 primarily supports keyboard matrix and joystick input.

- Implement the 8-by-8 keyboard matrix.
- Implement active-low joystick signals on appropriate port lines.
- Resolve row/column scanning based on port direction and output values.
- Implement keyboard/joystick line interactions and ghosting behavior to the selected accuracy level.
- Generate CIA interrupts as appropriate.

### 12.3 CIA 2

CIA 2 controls the VIC-II bank selection and IEC serial bus lines.

- Implement port behavior and VIC-II bank selection.
- Implement IEC bus signal direction and level state.
- Connect to the virtual drive in the drive-emulation phase.
- Preserve timing and interrupt semantics.

### 12.4 Testing

Test timers, underflow, interrupts, data direction, port pin resolution, keyboard scanning, joystick lines, and VIC-II bank selection. Add IEC bus tests when the drive subsystem is introduced.

## 13. Keyboard and joystick input

### 13.1 Input architecture

The Swift frontend translates physical keyboard/game-controller events into abstract C64 input transitions. The C core receives transitions and updates the keyboard matrix or joystick pin state. The core must not depend on key codes from AppKit, SwiftUI, or GameController.

### 13.2 Keyboard mapping

- Provide a configurable macOS-to-C64 mapping profile.
- Support Shift, Control, Commodore, Run/Stop, Restore, and function keys.
- Support key-down and key-up transitions, including key repeat policy.
- Provide a symbolic profile (the character typed on the Mac is the character typed on the C64) as the default, and a positional profile (keys in their C64 positions) as an option.
- Provide swapping of joystick ports 1 and 2.
- Handle modifier changes through AppKit modifier events.
- Release all held C64 keys when the display loses focus or the application is deactivated, unless a user preference explicitly requests another behavior.
- Provide an optional virtual keyboard view for keys that do not map naturally to a modern keyboard.
- Do not use SwiftUI button focus as the only keyboard input mechanism for the emulator display.

### 13.3 Joystick mapping

- Support joystick ports 1 and 2.
- Map GameController d-pad, thumbstick, and configurable buttons to active-low C64 joystick lines.
- Support keyboard-as-joystick profiles.
- Support configurable dead zones and directional thresholds.
- Handle controller connect/disconnect and release all inputs on disconnect.

### 13.4 Restore key

Model Restore as the appropriate NMI input behavior through the machine interface. Do not emulate Restore as a normal CIA keyboard-matrix key.

## 14. Cartridge subsystem

### 14.1 Initial cartridge support

Implement an extensible cartridge interface and support common CRT cartridge types incrementally. The first supported cartridge types must be explicitly listed in the compatibility documentation and tests.

### 14.2 Interface requirements

- Cartridge image metadata and validated ROM bank data.
- ROML/ROMH mapping and GAME/EXROM line behavior.
- Cartridge I/O windows where applicable.
- Reset behavior and bank switching.
- Cartridge-specific register reads/writes.
- Cartridge state serialization.

### 14.3 Future expansion

Additional cartridge families may be added without changing the main memory/PLA interface. Unsupported cartridge types must return a clear error and must not be silently mapped as a different type.

## 15. Media formats and loading

Media files are read by the Swift frontend using Foundation. The C core receives a byte buffer and performs format parsing/validation. The core must copy any bytes it needs after the call returns.

### 15.1 PRG files — required first

- Validate the two-byte load address and payload length.
- Load into emulated memory through the documented machine loader path.
- Support loading at the file's declared address.
- Provide explicit handling for files that overlap ROM or I/O areas.
- Report malformed/empty files and address-space overflow safely.

### 15.2 D64 disk images

- Support standard 35-track D64 first; add 40-track variants if implemented.
- Validate image length and optional error-byte tables.
- Parse BAM and directory sectors.
- Display disk name, disk ID, file names, file types, and block counts.
- Extract PRG/SEQ/USR/REL files according to implemented support.
- Implement write protection and modified-image state.
- Host-side D64 browsing and extraction must work without 1541 firmware.
- Do not claim copy-protection/custom-loader compatibility from sector-level D64 parsing alone.

### 15.3 TAP cassette images

- Validate supported TAP versions and data lengths.
- Parse pulse data and expose datasette transport state.
- Support play, stop, rewind, fast-forward, and position.
- Connect tape pulse timing to the emulated datasette input line.
- Implement tape writing only when a correct and tested pulse encoding path exists; otherwise mark it unsupported.

### 15.4 CRT cartridge images

- Validate CRT header, chip packets, bank sizes, load locations, and cartridge type.
- Implement cartridge profiles explicitly.
- Reject unsupported or malformed cartridge types safely.

### 15.5 Later formats

- T64: tape archive/container (Phase 7).
- P00: PC64 program container (Phase 7).
- G64: track-level disk image.
- D71: 1571 disk image.
- D81: 1581 disk image.

### 15.6 Media safety

- Treat all media files as untrusted input.
- Check length, arithmetic overflow, offsets, sector bounds, and packet counts before access.
- Add fuzz tests for parsers where practical.
- Never execute host code contained in media files.
- Media loading must not block the C hardware cycle loop; parse/validate before mounting or perform the mount at a safe worker boundary.

## 16. 1541 disk drive subsystem

### 16.1 Intended architecture

The 1541 is a separate computer subsystem, not a directory parser. It requires its own CPU, RAM, ROM, VIA devices, disk controller/logic, and IEC bus interface.

### 16.2 Compatibility stages

1. **Host-side D64 support:** directory and file parsing; no drive firmware required.
2. **Simplified drive protocol:** a clearly documented compatibility bridge for a limited set of KERNAL disk commands, if needed as an interim step. It must not be described as full 1541 emulation.
3. **Drive computer emulation:** separate 6502-family CPU, ROM, RAM, VIA 6522 devices, drive DOS firmware, IEC signaling, and disk mechanics.
4. **Track/GCR fidelity:** rotational timing, GCR encoding, read/write head behavior, sync marks, and protection-sensitive behavior as validated.

### 16.3 IEC bus

Implement an explicit shared IEC bus model. The C64 CIA 2 and drive VIA endpoints must each drive and observe bus lines according to open-collector behavior. Avoid direct shortcuts that make the drive respond without modeling the relevant bus state.

## 17. Datasette subsystem

- Model the datasette as a timed peripheral attached to the appropriate C64 input/output signals.
- Support TAP image playback and tape transport state.
- Maintain pulse timing and tape position.
- Support motor control and play/stop behavior.
- Expose transport state to the SwiftUI media controls.
- Keep tape file I/O in the Swift application and pulse interpretation in the C core.

## 18. Native macOS frontend

### 18.1 Main window

The primary SwiftUI window must provide:

- A prominent C64 display region.
- Native toolbar controls for power, reset, pause/resume, disk, tape, and fullscreen where appropriate.
- Standard macOS menus and keyboard shortcuts.
- Status indicators for machine state, PAL/NTSC, drive/tape activity, and optional performance metrics.
- Access to Settings, Firmware/ROM Manager, Media Manager, and Debugger.
- Native macOS resizing and fullscreen behavior.
- Warp (unthrottled) mode, and separate soft reset and power cycle commands.
- A first-run setup screen when required firmware is missing, accepting ROM files by drag and drop.
- Developer details such as file paths and the program counter belong in Settings or the debugger, not the main window.
- A layout that keeps the emulated display visually central and does not make utility panels obscure it unnecessarily.

The UI should feel like a macOS application, not a raygui or game-engine menu. Use native SwiftUI controls, navigation, sheets, inspectors, commands, menu items, and file panels. The emulator display is the exception: it is a specialized Metal-backed view hosted inside SwiftUI.

### 18.2 Suggested SwiftUI view structure

- `EmuC64App`: application entry and scene definitions.
- `MainWindowView`: main application layout.
- `EmulatorToolbar`: power/reset/pause and media actions.
- `EmulatorDisplayContainer`: hosts the Metal-backed display view.
- `SettingsView`: machine, video, audio, input, and path settings.
- `FirmwareManagerView`: ROM roles, paths, fingerprints, and status.
- `MediaManagerView`: disks, tapes, cartridges, and recent items.
- `DebuggerWindow`: CPU, disassembly, memory, and hardware diagnostics.
- `AppModel`: observable UI-facing application state.
- `EmulatorController`: lifecycle, worker control, command queue, and C API boundary.

Views must not call low-level C functions directly. They use observable models/controllers and typed commands.

### 18.3 Metal display integration

- Use `MTKView` for the C64 display.
- Host `MTKView` inside SwiftUI through `NSViewRepresentable`.
- Use the representable coordinator or a dedicated renderer object to manage `MTKViewDelegate`, Metal device, command queue, pipelines, and textures.
- The C core generates the logical raster framebuffer. Metal only presents and transforms it; it must not reimplement VIC-II graphics.
- Convert or upload the core's documented pixel format into a Metal texture.
- Keep the framebuffer resolution independent from the window size.
- Preserve pixel aspect/display aspect according to the selected machine/display profile.
- Support nearest-neighbor/integer scaling and an optional smooth scaling mode.
- Support fullscreen and window resizing.
- Implement CRT scanlines, curvature, phosphor mask, and chromatic effects only as optional Metal shaders. Effects must be disabled by default or configurable, and must not change the emulated pixels.
- Keep Metal work off the C emulation thread. Do not create/update `MTLTexture` objects from the C core.
- Release frame leases promptly and guarantee that the renderer cannot access a buffer after its lease is released.

### 18.4 Keyboard focus and AppKit integration

- Embed a small custom `NSView` or `NSView` subclass through `NSViewRepresentable` to receive `keyDown`, `keyUp`, and modifier transitions reliably.
- The display view must be able to become first responder while active.
- The Swift input layer maps AppKit key codes to abstract C64 key identifiers.
- Implement keyboard focus entry/exit and application deactivation behavior explicitly.
- Ensure menu shortcuts and emulator keys do not conflict without a documented priority policy.
- Use GameController for physical controller discovery and state; keep its framework types out of the C API.

### 18.5 File selection and media UX

- Use SwiftUI `.fileImporter`/`.fileExporter` where suitable, or AppKit `NSOpenPanel`/`NSSavePanel` for cases requiring tighter macOS integration.
- File panels must be presented by Swift application services, never by the C core.
- Support security-scoped URL access when a selected file is outside the app's sandbox/container and the distribution model requires it. Start security-scoped access before reading and stop it after the read completes.
- Copy required ROM/media bytes into app-owned memory through the C API; do not keep stale file URLs as hardware state.
- Provide recent-media access only when the app can reopen the corresponding URL under the current security model.

### 18.6 Accessibility and app behavior

- Use accessible labels and tooltips for toolbar buttons and utility controls.
- Ensure menus and core controls are keyboard navigable.
- Respect system appearance unless the product later introduces an explicit theme setting.
- Support standard macOS window close, reopen, and quit behavior.
- Prevent accidental machine destruction when closing auxiliary debugger/settings windows.

## 19. Audio integration with AVFoundation

### 19.1 Audio data path

```text
C64 master cycles
      |
      v
C17 SID synthesis
      |
      v
Preallocated SPSC PCM ring buffer
      |
      v
AVAudioSourceNode render block
      |
      v
AVAudioEngine output chain
      |
      v
macOS audio device
```

### 19.2 Requirements

- The C core generates PCM from SID emulated time and writes samples to a bounded preallocated ring buffer.
- Configure `AVAudioEngine` with an `AVAudioSourceNode` or an equally suitable AVAudioUnit approach.
- The source node callback reads from the C ring buffer using a bounded, non-blocking API.
- The callback must fill missing samples with silence and must not wait for emulation.
- Initialize and tear down the audio engine independently from machine creation so silent emulation remains possible when audio setup fails.
- Support sample-rate negotiation. The core's sample generation must use the active output sample rate or a documented resampling stage.
- Handle pause, resume, reset, state load, sample-rate change, and audio-device interruption without long bursts of stale samples.
- Expose mute and volume controls. Apply host volume without changing SID register state.
- Report audio underruns/overruns and ring fill level in diagnostics.
- Correct drift between emulated time and the audio device by adjusting the sample rate slightly from the ring's fill level, keeping it near half full.

### 19.3 Real-time callback restrictions

The AVAudioSourceNode render block may execute on a real-time audio thread. It must not:

- Allocate or deallocate memory.
- Perform file or network I/O.
- Call SwiftUI, AppKit, OSLog, or actor-isolated UI state.
- Dispatch synchronously to another queue.
- Acquire a lock that can be held by the emulator or UI thread.
- Wait for the emulation worker.
- Construct transient collections or perform work with unbounded execution time.

Keep callback state immutable after startup except for lock-free counters/configuration with documented memory ordering. Verify exact callback behavior against the selected macOS SDK and AVFoundation documentation.

## 20. Runtime loop and command processing

### 20.1 Emulator worker

- The Swift `EmulatorController` owns a dedicated worker context for machine mutation and execution.
- The worker advances the C core in bounded cycle chunks based on host monotonic time and the selected PAL/NTSC profile.
- UI actions are sent as commands and applied by the worker at safe boundaries.
- The worker publishes simple immutable/copy snapshots for UI status.
- The audio callback consumes the C audio ring concurrently.
- The Metal renderer consumes completed frame leases concurrently.
- Debugger pause/step commands synchronize with the worker and must not race with normal execution.

### 20.2 Main loop responsibilities

The SwiftUI main actor must not run the emulation loop. Its responsibilities are presentation and command submission only.

Conceptual worker loop:

```swift
while !shouldStop {
    applyPendingCommandsAtSafeBoundary()

    let elapsed = monotonicClock.timeSinceLastIteration()
    let cycles = pacingAccumulator.cycles(for: elapsed, profile: machineProfile)

    if isRunning && cycles > 0 {
        core.run(cycles: cycles)
    }

    publishStatusSnapshotIfNeeded()
    paceWorkerWithoutBusySpinning()
}
```

This is conceptual pseudocode. The implementation must use bounded work, avoid permanent busy spinning, handle debugger pauses and long host stalls, and preserve emulated time deterministically.

### 20.3 Command model

Use typed commands for:

- Power on/off and reset.
- Pause/resume and warp mode.
- Key down/up and joystick state.
- Firmware load/reload.
- Media mount/eject.
- Save/load state.
- Breakpoint add/remove and single-step.
- Machine/video/audio configuration changes.

File reading and validation should normally happen on an application service queue before posting a mount/load command. The worker receives immutable byte buffers or owned command payloads with explicit lifetime rules.

## 21. Save states and persistence

### 21.1 Save-state contents

A complete save state must include:

- CPU registers and internal execution state.
- RAM and color RAM.
- Processor port and PLA state.
- VIC-II registers, raster/cycle position, DMA state, and internal pipeline state as required by accuracy level.
- SID registers, oscillator phases, envelope state, filter state, and sample phase.
- CIA registers, timers, interrupt state, and serial state.
- Cartridge state and selected banks.
- Disk/tape/drive state, mounted-media identity, and modified media state as required.
- Machine model, PAL/NTSC profile, and firmware fingerprints.
- Master cycle count and scheduler phases.

### 21.2 Format

- Use a versioned, explicitly serialized binary container.
- Include magic bytes, format version, machine profile, section identifiers, section sizes, and checksums.
- Give each section its own version number, so one chip's state can change without invalidating the others.
- Do not serialize pointers, native C struct layout/padding, atomics, synchronization primitives, Swift objects, Metal resources, audio engine objects, or host file handles.
- Reject truncated, malformed, unsupported-version, and incompatible-firmware states safely.
- Allow future optional sections without corrupting older supported state readers.

### 21.3 Behavior

- Support manual save/load slots and quick save/load.
- Restore at a safe worker boundary.
- Clear or resynchronize audio/video output buffers after restore.
- Restore mounted-media state consistently, or reject the state if required media bytes are unavailable and cannot be embedded.
- Provide optional screenshot thumbnails generated by the Swift frontend, stored as sidecar metadata or a container section.

### 21.4 Persistence outside save states

Persist configuration, recent files, selected firmware paths, input mappings, display/audio preferences, and UI layout using Swift `Codable` and JSON. Keep all user data in the application support directory, never in the bundle or source tree.

## 22. Configuration

### 22.1 Example configuration

The exact schema may evolve, but it must remain versioned and validated.

```json
{
  "schema_version": 1,
  "paths": {
    "rom_directory": "roms",
    "basic_rom": "c64/basic.rom",
    "kernal_rom": "c64/kernal.rom",
    "chargen_rom": "c64/chargen.rom",
    "drive1541_rom": "drive1541/1541.rom"
  },
  "machine": {
    "model": "C64",
    "video_standard": "PAL",
    "sid_model": "6581"
  },
  "video": {
    "integer_scaling": true,
    "aspect_mode": "c64",
    "crt_effect": "off",
    "palette": "default"
  },
  "audio": {
    "enabled": true,
    "volume": 0.8,
    "preferred_sample_rate": 48000
  },
  "input": {
    "keyboard_profile": "default",
    "joystick_port_1": "keyboard",
    "joystick_port_2": "game-controller"
  }
}
```

### 22.2 Configuration rules

- Use a schema version and migration path.
- Validate enum values, numeric ranges, and paths.
- Preserve unknown optional settings only when safe and intentional.
- An empty or missing path value means the documented default; it must not resolve relative to the process working directory.
- Resolve relative ROM paths against the resolved ROM root, not the bundle or current directory.
- Keep UI-only settings in Swift; machine configuration passed to C must use the public C configuration structs.
- Write configuration atomically (temporary file followed by replace) to avoid truncation on crash.

## 23. Debugger and diagnostics

### 23.1 CPU debugger

- CPU register viewer.
- Disassembly around PC.
- Single-step and step-over where meaningful.
- Run, pause, and reset.
- Breakpoints by address.
- Optional bus-cycle/instruction trace.

### 23.2 Memory tools

- Hex memory viewer.
- Memory search.
- Read/write inspection with explicit side effects warning for I/O addresses.
- ROM/RAM/I/O mapping status.
- Optional memory editing while paused.

### 23.3 Hardware diagnostics

- VIC-II raster line/cycle and register viewer.
- CIA timer/interrupt state.
- SID register/voice state.
- PLA banking state.
- IEC bus line state.
- Media/drive status.

### 23.4 Performance diagnostics

- Emulated cycles per host second.
- Emulation speed percentage.
- UI/render frame rate.
- Audio ring fill level and underrun count.
- Video frame drops due to frame-buffer pressure.
- Worker utilization and catch-up events.

Debugger windows must be native SwiftUI views. They obtain copied snapshots through the controller and must not inspect mutable C structs directly.

## 24. Repository and project structure

The following is the intended logical structure. Exact Xcode-generated files may vary, but the separation of concerns must remain.

```text
emu-c64/
├── AGENTS.md
├── SPECS.md
├── PROMPTS.md
├── PLAN.md
├── README.md
├── LICENSE
├── CMakeLists.txt
├── CMakePresets.json
├── .clang-format
│
├── Packages/
│   ├── M6502/                     # standalone 6502 CPU library; no C64 knowledge
│   │   ├── CMakeLists.txt
│   │   ├── Package.swift
│   │   └── Sources/M6502/
│   └── C64Core/
│       ├── Package.swift
│       └── Sources/
│           └── C64Core/
│               ├── include/
│               │   ├── C64Core.h
│               │   └── module.modulemap
│               ├── core/
│               ├── machine/
││               ├── memory/
│               ├── video/
│               ├── audio/
│               ├── io/
│               ├── hardware/
│               ├── peripherals/
│               ├── media/
│               ├── state/
│               ├── debugger/
│               └── internal/
│
├── macos/
│   ├── EmuC64.xcodeproj/
│   ├── EmuC64/
│   │   ├── App/
│   │   ├── Models/
│   │   ├── Controllers/
│   │   ├── Bridge/
│   │   ├── Views/
│   │   ├── Graphics/
│   │   ├── Audio/
│   │   ├── Input/
│   │   ├── Services/
│   │   └── Resources/
│   └── EmuC64Tests/
│
├── tests/
│   ├── unit/
│   ├── component/
│   ├── integration/
│   ├── test_data/
│   └── fuzz/
│
├── docs/
│   ├── architecture.md
│   ├── c-api.md
│   ├── roms.md
│   ├── timing.md
│   ├── media-formats.md
│   ├── compatibility.md
│   └── development.md
│
├── scripts/
│   ├── build-core.sh
│   ├── test-core.sh
│   └── validate-build-configs.sh
│
└── third_party/
    └── unity/   # if vendored; otherwise pinned CMake dependency
```

### 24.1 Module responsibilities

**C core modules**

- `core/`: shared types, the bus interface and error helpers that every component may include.
- `machine/`: machine lifecycle, clock, scheduler and machine profiles; wires the components together.
- `memory/`: RAM, color RAM, ROM banks, CPU/VIC memory views.
- `video/`: VIC-II registers, raster pipeline, frame generation, frame exchange.
- `audio/`: SID registers, oscillators, envelopes, filters, PCM ring buffer.
- `io/`: CIA devices, keyboard matrix, joystick lines.
- `hardware/`: PLA, the 6510 processor port (a thin layer over the standalone 6502 library `Packages/M6502`; see `docs/cpu-6510.md`), system bus, cartridge connector, IEC bus abstractions.
- `peripherals/`: 1541 drive, datasette, drive-side CPU/VIA.
- `media/`: PRG/D64/TAP/CRT parsers and mount representations.
- `state/`: explicit save-state encoder/decoder.
- `debugger/`: breakpoints, snapshots, traces, memory inspection.

**Swift frontend modules**

- `App/`: application entry, scenes, commands, and app lifecycle.
- `Models/`: observable app/UI state and typed settings models.
- `Controllers/`: emulator lifecycle and worker orchestration.
- `Bridge/`: narrow wrappers around imported C API.
- `Views/`: SwiftUI windows, settings, media, firmware, and debugger screens.
- `Graphics/`: `MTKView` host, Metal renderer, shaders, frame upload.
- `Audio/`: AVAudioEngine setup and real-time source node.
- `Input/`: AppKit keyboard view, key mapping, GameController integration.
- `Services/`: path resolution, config persistence, file access, ROM/media loading.

## 25. Build, packaging, and developer workflow

### 25.1 C core build

- Configure a C-only CMake project with `project(emu-c64-core LANGUAGES C)`.
- Require CMake 3.21 or newer.
- Require C17 with `CMAKE_C_STANDARD 17`, `CMAKE_C_STANDARD_REQUIRED ON`, and `CMAKE_C_EXTENSIONS OFF` on all first-party C targets.
- Build a static `c64_core` library from the C17 source tree.
- Build `c64_core_tests` using Unity.
- Provide Debug and Release presets.
- Apply warning flags and sanitizers where supported.
- The C core must build and test independently of Xcode/SwiftUI on macOS.

### 25.2 macOS app build

- Use an Xcode project with a SwiftUI app target.
- Consume the local Swift package `Packages/C64Core`, which exposes the C17 public API.
- Set the package target's C language standard to C17.
- Keep the SwiftPM source list aligned with the CMake source list. Prefer a single documented source manifest or a verification script to detect drift.
- Link required Apple frameworks explicitly: SwiftUI, AppKit, Metal, MetalKit, AVFoundation, GameController, Foundation, and CryptoKit as needed.
- Use XCTest for Swift-side tests.
- Set signing, sandbox, entitlements, bundle identifier, and deployment target deliberately. Do not add broad permissions that are not required.
- Do not bundle ROM images or commercial media.

### 25.3 Build commands

The implementation must document the exact commands selected for the repository. Baseline examples:

```sh
# Build and test the portable C core
cmake --preset macos-debug
cmake --build --preset macos-debug
ctest --preset macos-debug --output-on-failure

# Open the native macOS project
open macos/EmuC64.xcodeproj

# Build/test using the project scheme (scheme name may be fixed in Phase 0)
xcodebuild -project macos/EmuC64.xcodeproj \
  -scheme EmuC64 -configuration Debug \
  -destination 'platform=macOS' build

xcodebuild -project macos/EmuC64.xcodeproj \
  -scheme EmuC64 -configuration Debug \
  -destination 'platform=macOS' test
```

These commands are templates until the actual presets and scheme are created. Do not leave the README claiming commands work before verifying them.

### 25.4 CI

CI must:

- Build C17 core in Debug and Release.
- Run Unity tests.
- Run sanitizers on a supported macOS runner.
- Build and test the SwiftUI app with the selected Xcode version.
- Run Swift tests.
- Run formatting and static analysis.
- Verify the CMake and SwiftPM C source lists/configurations remain synchronized.
- Avoid claiming support for an architecture or macOS version not actually built/tested.

### 25.5 Packaging

- Package as a standard signed/notarized macOS application when distribution is introduced.
- Keep firmware and user files outside the app bundle.
- Include third-party license notices.
- Provide first-run firmware setup instructions.
- Preserve user data across app upgrades. Any uninstall cleanup must be explicit and separately confirmed.

## 26. Testing and validation strategy

### 26.1 Unit testing

Each hardware component must have isolated tests.

| Component | Test focus |
|---|---|
| CPU | Instructions, flags, addressing, interrupts, bus sequences |
| Memory/PLA | Banking, RAM/ROM/I/O, open bus, color RAM |
| VIC-II | Modes, raster, sprites, collisions, DMA |
| SID | Waveforms, phase, envelopes, filters, sample determinism |
| CIA | Timers, interrupts, ports, serial behavior |
| Cartridge | Header/type validation, banks, mapping |
| Media parsers | Length, offsets, tracks/sectors, packets, malformed files |
| Save states | Round-trip, versioning, corruption, incompatibility |
| Path/config services | Defaults, overrides, migrations, atomic writes |
| Swift bridge | Ownership, error propagation, frame/audio buffer access |

### 26.2 Integration testing

Test complete machine behavior:

- Cold boot and reset.
- BASIC startup and commands.
- BASIC program execution.
- PRG loading.
- Keyboard matrix scanning and modifiers.
- Joystick input.
- Video output and raster interrupts.
- SID playback.
- D64 directory listing and file loading.
- TAP playback.
- Cartridge loading.
- Save/restore.
- App launch without ROMs and subsequent firmware setup.
- App foreground/background, focus loss, audio interruption, and clean shutdown.

### 26.3 Compatibility testing

Use legally obtained test ROMs and public test suites. Record source, license, expected environment, and test result. Suitable reference resources include:

- [VICE source code](https://github.com/VICE-Team/svn-mirror) as a behavioral reference only, not as an implementation dependency.
- [VirtualC64](https://github.com/dirkwhoffmann/virtualc64), likewise as a behavioral reference only.
- Do not copy code from either into this MIT project: VICE, reSID and the VirtualC64 application are GPL, and the VirtualC64 core is MPL-2.0.
- [Klaus 6502/65C02 functional tests](https://github.com/Klaus2m5/6502_65C02_functional_tests).
- [SingleStepTests 65x02](https://github.com/SingleStepTests/65x02).
- [Commodore 64 technical resources](https://ist.uwaterloo.ca/~schepers/MJK/).

Do not bundle copyrighted firmware or copyrighted commercial software unless redistribution rights are documented.

### 26.4 Regression testing

- Store deterministic expected CPU traces and selected frame/audio hashes.
- Record machine model, firmware hashes, timing profile, and relevant settings with every regression result.
- Update baselines only after review of the behavioral change and its reference evidence.

### 26.5 Fuzz testing

Fuzz PRG, D64, TAP, CRT, and save-state parsers. Test random/truncated inputs, integer overflow, malformed offsets, and unreasonable sizes. Core must reject invalid inputs without out-of-bounds access or uncontrolled allocation.

### 26.6 Swift/frontend testing

- Unit-test path resolution, config decoding/migration, ROM validation, key mapping, and typed command behavior.
- Test the C bridge's error and ownership contracts.
- Test Metal frame upload and scaling using deterministic fixture frames.
- Test audio setup failure and buffer underrun behavior where testable.
- UI tests should cover first launch without firmware, firmware selection, machine boot workflow, file import, settings, and shutdown.
- Do not make tests depend on proprietary ROMs. Use generated fixtures and test-only assets with verified provenance.

## 27. Performance, reliability, and maintainability

### 27.1 Performance

- Sustain PAL/NTSC real-time speed on the documented baseline Mac hardware.
- Keep the UI responsive while emulation runs.
- Avoid frame/audio buffer allocation in the hot path.
- Keep audio render callback bounded and non-blocking.
- Do not perform disk I/O or SwiftUI updates on the emulation worker.
- Metal presentation must not stall the emulation worker.
- Report speed shortfalls rather than silently skipping machine cycles.

### 27.2 Reliability

- Invalid firmware/media/state files must fail safely with actionable errors.
- Missing ROMs must not prevent opening the app or using firmware/media management.
- Audio initialization failure must not prevent silent emulation.
- Window closure and app termination must stop workers and callbacks cleanly.
- Application upgrades must not delete user firmware, media, or save states.
- No untrusted media input may trigger host code execution.

### 27.3 Maintainability

- Each hardware component must have an explicit interface and tests.
- The C core must not include Apple framework headers.
- The Swift frontend must not replicate C64 hardware behavior.
- No global mutable machine state.
- Hardware timing assumptions and compatibility gaps must be documented.
- Keep the public C API minimal and versioned.

## 28. ROM management, storage, and legal requirements

### 28.1 Default application data directory

The macOS application data directory is:

```text
~/Library/Application Support/emu-c64/
```

Resolve the current user's Application Support directory through Foundation (`FileManager`/URL APIs); do not hard-code the home-directory string when a platform API is available. The documented path is the standard non-containerized macOS location. If the app is built with App Sandbox, Foundation may resolve to the app container's Application Support directory instead; Phase 0 must record the selected distribution/sandbox model and document the effective path. Do not silently claim access to an arbitrary home-directory path from a sandboxed build.

For development, automated testing, and advanced portable setups, an optional `EMU_C64_HOME` environment variable may override the application data directory. It must contain a non-empty absolute path. If it is relative, empty, invalid, or unusable, report a clear diagnostic and fall back to the platform default. Do not silently accept a relative path. If App Sandbox is enabled, the override must be inside an allowed container location or be backed by an explicit security-scoped access mechanism; otherwise reject it and explain why. The sandbox/distribution choice must be finalized during Phase 0.

Windows/Linux data locations are not part of the current SwiftUI app deliverable. Future frontends must define their native application-data conventions without changing the C core API.

### 28.2 Directory layout

Create the following directories on first launch, idempotently:

```text
emu-c64/
├── config.json
├── roms/
│   ├── c64/
│   │   ├── basic.rom
│   │   ├── kernal.rom
│   │   └── chargen.rom
│   └── drive1541/
│       └── 1541.rom
├── media/
├── states/
├── screenshots/
└── logs/
```

The source repository must not contain a runtime `roms/` directory. Test-only firmware fixtures must be synthetic or lawfully redistributable, and must live under a clearly named test-only directory.

### 28.3 Default ROM files

| Role | Default relative path | Expected size / rule | Required when |
|---|---|---|---|
| BASIC | `c64/basic.rom` | 8 KiB | Standard C64 BASIC boot |
| KERNAL | `c64/kernal.rom` | 8 KiB | Standard C64 boot/runtime |
| Character generator | `c64/chargen.rom` | 4 KiB | Character display using ROM glyphs |
| 1541 firmware | `drive1541/1541.rom` | Determined by selected drive ROM profile | Full 1541 drive CPU/firmware emulation |

The base C64 machine requires valid BASIC, KERNAL, and character ROMs unless the selected machine profile explicitly provides compatible replacement firmware or does not require a given ROM.

### 28.4 Discovery and configuration

- Default ROM root is `<application-data-directory>/roms/`.
- The `paths.rom_directory` configuration value defaults to `roms` relative to the application data directory.
- If `paths.rom_directory` is absolute, use it as supplied after validation. If relative, resolve it against the application data directory, never the process working directory or app bundle.
- Optional per-ROM overrides are `basic_rom`, `kernal_rom`, `chargen_rom`, and `drive1541_rom`. Empty/missing values use the conventional filename under the resolved ROM root. Relative overrides resolve against the resolved ROM root; absolute overrides are used as supplied.
- Never search the executable/bundle directory or current working directory implicitly. Never recursively scan the computer.
- The Firmware Manager must display each firmware role, resolved path, expected size, actual size, SHA-256, recognized revision (if known), and status (`valid`, `missing`, `invalid`, or `unrecognized`).
- Permit selecting a custom ROM root and individual files through native macOS file panels.
- Validate files before passing bytes to the C core. Use CryptoKit SHA-256 for fingerprints in the macOS application layer. A correctly sized ROM with an unknown hash may be accepted but must be labelled unrecognized; do not claim a revision without a verified fingerprint database.
- The core copies firmware bytes and the provided fingerprint into emulator-owned memory. It must not retain the Swift `Data` pointer.
- Do not modify user-supplied ROM files, create empty/fake files, or download firmware.
- The application must start when firmware is missing. It must clearly report missing/invalid required firmware and block only operations that require it.
- Host-side D64 parsing, directory display, and extraction must work without 1541 firmware.
- ROM fingerprints must be included in save-state compatibility metadata. A save state must not silently restore against incompatible firmware.
- Keep all firmware and user data outside the application bundle. Preserve it across application upgrades; deletion must require a separate explicit user action.

### 28.5 Legal requirements

The project must not distribute proprietary Commodore firmware or commercial games without documented redistribution permission. Provide instructions for users to supply ROMs they are legally entitled to use. Third-party dependency notices must be included in development and release distributions.

## 29. Phased implementation plan

✅ marks a finished phase; `PLAN.md` records what each one left out. Phases are ordered by dependency. Each phase must end with a working, testable deliverable. Detailed execution tasks are in `PLAN.md`; executable agent prompts are in `PROMPTS.md`.

### Phase 0 — Repository, C17 core package, and native macOS shell ✅ Done

- Establish the CMake C17 core and Unity tests.
- Create the local Swift package exposing the same C core public API.
- Create the SwiftUI macOS Xcode application and import the local core package.
- Implement application data path resolution and directory creation.
- Create the initial native window, menu commands, app model, and placeholder Metal display host.
- Add the project instruction/documentation baseline and CI.

**Gate:** C core builds/tests independently; SwiftUI app launches; C17 is enforced; the app can import the C API; core contains no Apple framework imports; data directory tree is created correctly.

### Phase 1 — Core types, bus, memory, and 6510 CPU ✅ Done

- Implement core types, test bus, RAM, CPU state, 6510 processor port, official instructions, addressing modes, and trace/disassembler foundations.
- Establish a CPU execution representation that can evolve into per-bus-cycle execution.

**Gate:** Official CPU instruction and addressing tests pass to the documented level; no host undefined behavior is known; CPU tests run without the macOS app.

### Phase 2 — PLA, ROM management, machine reset, and BASIC boot ✅ Done

- Implement the PLA and memory banking.
- Implement Swift ROM discovery/validation/selection and C firmware loading from byte buffers.
- Implement machine configuration, reset, and BASIC/KERNAL startup.

**Gate:** With user-supplied compatible firmware, the machine reaches BASIC READY; missing firmware diagnostics work; memory banking tests pass.

### Phase 3 — VIC-II functional video and Metal presentation ✅ Done

- Implement VIC-II registers and modes, sprites, palette and raster output on a per-cycle sequencer, with badline and sprite bus stalls.
- Add the CPU's RDY input and per-source IRQ and NMI lines.
- Implement the C frame publication API and Swift Metal/MTKView renderer.

**Gate:** BASIC display and supported text/bitmap/sprite test programs render in the SwiftUI window with stable aspect ratio and scaling.

### Phase 4 — CIA, keyboard, and joystick ✅ Done

- Implement CIA ports/timers/interrupts.
- Implement the keyboard matrix and CIA joystick lines.
- Implement AppKit key capture, key mapping, focus-loss release, and GameController support.

**Gate:** User can type in BASIC and configured joystick test programs detect input.

### Phase 5 — SID audio and AVFoundation output ✅ Done

- Implement SID registers, oscillators, waveforms, ADSR, filters, and sample generation.
- Implement C audio ring buffer and AVAudioSourceNode/AVAudioEngine integration.

**Gate:** SID test programs play stable audio; mute/output failure does not stop emulation; callback remains bounded and non-blocking.

### Phase 6 — CPU/VIC-II timing and compatibility ✅ Done

- Close the timing gaps left by Phase 3's sequencer: arbitration edge cases and chip-revision differences. (The CPU already executes one bus cycle at a time.)
- Schedule or sleep idle chips only if measurements show it is needed.
- Validate PAL/NTSC profiles and timing-sensitive tests.

**Gate:** Cycle-level behavior is demonstrated by automated tests; only validated behavior is described as cycle-accurate.

### Phase 7 — PRG, D64, TAP, and CRT media support

- Implement media parser APIs operating on caller-supplied byte buffers.
- Add Swift file-import flows and native media management UI.
- Implement PRG loading, D64 host-side file browsing, TAP playback, and supported CRT cartridges.
- Load programs from T64 and P00, warp while the tape motor runs, and add pause-in-background, run-or-load drop targets, and joystick autofire.

**Gate:** Supported media can be imported, validated, mounted, used, and ejected safely; malformed media is rejected.

### Phase 8 — Save states and debugger

- Implement versioned C state serialization and compatibility validation.
- Add Swift file persistence, save slots with thumbnails, automatic snapshots for going back a few seconds, and debugger UI with a bus/DMA overlay and labels.

**Gate:** Save/load round-trip works; corrupt/incompatible files are rejected; debugger can pause, inspect, step, and resume.

### Phase 9 — Full 1541 drive emulation

- Implement drive CPU, RAM, ROM, VIA devices, IEC bus, drive DOS execution, and disk mechanics incrementally.
- Extend disk support toward track/GCR behavior as required.

**Gate:** Standard DOS disk operations work through the emulated drive; custom-loader compatibility is separately measured.

### Phase 10 — Accuracy, polish, and release hardening

- Improve VIC-II/SID/chip-revision behavior and cartridge families.
- Improve native macOS UX, preferences, keyboard profiles, display effects, and accessibility.
- Run fuzzers, sanitizers, regression tests, and release packaging.
- Optionally, where hardening is not at risk: a speed setting, video recording, `.sid` tune playback, a second and third SID, input recording and playback, more CRT effects, mouse and paddles, REU, and run-ahead.

**Gate:** macOS release builds and tests pass on documented architectures; known limits and supported formats are published; no proprietary firmware/software is bundled without authorization.

## 30. Definition of done

A feature is complete only when:

1. Its behavior and ownership are documented.
2. Its implementation is isolated behind the relevant C or Swift interface.
3. Unit tests cover normal behavior and important edge cases.
4. Integration tests cover its interaction with connected hardware/frontend code.
5. Invalid input or unsupported configurations fail safely.
6. Diagnostics are useful without flooding normal execution or a real-time callback.
7. The feature does not introduce Apple framework dependencies into the C core.
8. Its limitations are stated honestly in compatibility documentation.
9. All relevant CMake and SwiftPM/Xcode build paths compile.

A release is complete only when acceptance criteria pass, supported macOS architectures build, third-party licenses are included, and no proprietary firmware/software has been bundled without authorization.

## 31. Decisions to finalize during Phase 0

The following choices must be recorded before Phase 0 is accepted:

- Minimum macOS deployment target and Xcode version.
- Initial machine profile (PAL default is recommended) and default VIC-II/SID revisions.
- Whether the first Metal renderer uses only BGRA8 or supports both BGRA8/RGBA8.
- Exact C17 core source-manifest strategy shared by CMake and SwiftPM.
- Whether the first audio implementation uses `AVAudioSourceNode` or an Audio Unit wrapper; whichever is selected must satisfy the real-time callback constraints.
- Exact initial keyboard layout and default mapping profile.
- Whether the first worker implementation uses `Thread` or a dedicated dispatch-backed worker; machine ownership and serialization requirements are unchanged.

Do not reopen the primary architecture decisions: C17 core, SwiftUI macOS frontend, Metal/MetalKit video, AVFoundation audio, AppKit keyboard integration, GameController joystick integration, and no raylib/raygui/SDL.

## 32. Reference documentation

- [Apple SwiftUI `NSViewRepresentable`](https://developer.apple.com/documentation/swiftui/nsviewrepresentable) — hosting AppKit views in SwiftUI.
- [Apple MetalKit `MTKView`](https://developer.apple.com/documentation/metalkit/mtkview) — Metal-backed view rendering.
- [Apple Swift/C interoperability](https://developer.apple.com/documentation/swift/imported-c-and-objective-c-apis) — importing C APIs into Swift.
- [Apple `AVAudioSourceNode`](https://developer.apple.com/documentation/avfaudio/avaudiosourcenode) — custom PCM source and render callback.
- [Apple GameController](https://developer.apple.com/documentation/gamecontroller) — game controller discovery and input.
- [CMake Xcode generator](https://cmake.org/cmake/help/latest/generator/Xcode.html) — project generation and Swift support details.
- [Swift Package Manager module maps](https://docs.swift.org/swiftpm/documentation/packagemanagerdocs/modulemaps/) — C module exposure.
- [CMake `C_STANDARD`](https://cmake.org/cmake/help/latest/prop_tgt/C_STANDARD.html) — C language standard selection.
- [Klaus 6502 functional tests](https://github.com/Klaus2m5/6502_65C02_functional_tests).
- [SingleStepTests 65x02](https://github.com/SingleStepTests/65x02).
- [VICE source mirror](https://github.com/VICE-Team/svn-mirror) — behavioral reference only.

## 33. wxWidgets frontend

A second desktop application for Linux and Windows that behaves like the SwiftUI app, using the same C core. macOS is a supported development host, but the SwiftUI app stays the macOS product. It is not built yet; PLAN.md Phase 11 sequences it.

### 33.1 Boundaries

- All of its code lives in `frontends/wx/`. It is the only place where C++ (C++17) and a C++ runtime are allowed.
- It uses only the public C headers, included inside `extern "C"`. A change it needs in the core is a normal core change: C17, tested, and available to both frontends.
- It does not emulate hardware. Neither the core build nor the macOS app may depend on it: CMake builds it only with `-DC64_BUILD_WX=ON` (off by default) and enables C++ only then.
- Behavior that must match the SwiftUI app (pacing, key mapping, PETSCII typing, label files, settings) is ported with the matching XCTest cases as C++ tests, so that drift shows up as a test failure.

### 33.2 Technology

| Need | Choice |
|---|---|
| Windows, menus, toolbar, dialogs | wxWidgets 3.2 or later, one pinned release |
| Video | `wxGLCanvas` with OpenGL 3.3 core; GLSL versions of the scaling and CRT shaders |
| Audio output | miniaudio, pinned |
| Keyboard | `wxEVT_KEY_DOWN` / `wxEVT_KEY_UP` with raw key codes, one mapping table per platform |
| Gamepad | `wxJoystick` if it passes the 11.5 evaluation; another library needs a recorded decision. SDL stays excluded |
| Settings | the same `config.json` schema, read with a pinned JSON library |
| ROM fingerprints | SHA-256 from a small, pinned, permissively licensed implementation |
| Tests | Unity is for C; C++ tests use a pinned test framework chosen in 11.1 |

Every dependency is pinned and listed with its license. The build must not download anything without saying so.

### 33.3 Threading and ownership

The rules of §5.2 and §19.3 apply unchanged:

- One worker thread owns the `C64Machine`. The UI sends it typed commands through a queue; no window calls a mutating C function.
- The worker never calls wxWidgets. It reports to the UI by posting events.
- The audio callback only reads the core's audio ring, fills gaps with silence and updates lock-free counters.
- The renderer acquires a frame, copies it to its own memory and releases it at once.
- Keys and joystick switches are released when the window loses focus.

### 33.4 Data directory and files

`EMU_C64_HOME` follows the rules of §28.1. The default is `$XDG_DATA_HOME/emu-c64` (else `~/.local/share/emu-c64`) on Linux, `%APPDATA%\emu-c64` on Windows and the SwiftUI app's directory on macOS. The layout and ROM rules of §28 are the same. Save states come from the core and work in both apps. Saving settings keeps keys the frontend does not know, so the two apps can share one `config.json`.

### 33.5 Parity

The goal is the SwiftUI app's features: the main window with menus, toolbar and status bar; firmware setup; open, drag and drop and recent files; disks, the drive and the Media window; save states; keyboard, on-screen keyboard, joystick, paddles and mouse; display and sound settings; screenshots; and the debugger. Layout follows the SwiftUI app but uses the platform's own controls. Anything left out is listed in `docs/compatibility.md`.
