# Onboarding: the EmuC64 app

The macOS app around the emulator: SwiftUI for windows and menus, Metal for the picture,
AVFoundation for sound, AppKit and GameController for input. It owns everything the Mac provides:
files, devices and UI. It emulates nothing; that is [C64Core](onboarding-core.md).

## Get it running

You need macOS 14 or later on Apple silicon and Xcode 16 or later, with the Metal Toolchain
component (`xcodebuild -downloadComponent MetalToolchain`).

```bash
open macos/EmuC64.xcodeproj
```

Choose the **EmuC64** scheme and run. Tests from the command line:

```bash
xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -configuration Debug -destination 'platform=macOS' test
```

The app starts without ROMs and shows a setup sheet. To boot you need your own BASIC, KERNAL and
character ROMs ([roms.md](roms.md)). The tests need none: they use synthetic firmware.

To try things without touching your own settings, set `EMU_C64_HOME` to an absolute path. The
scheme's test action already does.

## Layout

All paths are under `macos/EmuC64/`. New files are picked up without editing the project. The file
types Finder can open are declared in `macos/Info.plist`.

| Folder | Contents | Start with |
|---|---|---|
| `App/` | Scenes, menus, preview model | `EmuC64App.swift` |
| `Models/` | `AppModel` and settings types | `AppModel.swift` |
| `Controllers/` | The emulator thread and its handle | `EmulatorWorker.swift` |
| `Bridge/` | Swift wrappers over the C API | `Machine.swift` |
| `Views/` | SwiftUI views and the Metal view host | `MainWindowView.swift` |
| `Graphics/` | Renderer, shaders, picture geometry | `DisplayRenderer.swift` |
| `Input/` | Keyboard, joysticks, mouse and paddles, the display's `NSView` | `InputController.swift` |
| `Audio/` | Audio device and rate correction | `AudioOutput.swift` |
| `Services/` | Files: data folder, config, ROMs, screenshots, save-state slots | `DataDirectory.swift` |

## Who owns what

```text
EmuC64App ─ AppModel ─┬─ DataDirectory, ConfigurationStore, Firmware services
    │                 └─ EmulatorController ─ EmulatorWorker (thread) ─ Machine ──▶ C64Core
    ├─ InputController ◀─ EmulatorView (keys), VirtualKeyboardView, GameController
    ├─ MainWindowView ─ EmulatorDisplayContainer ─ MetalDisplayView ─ DisplayRenderer
    │                └─ FirmwareSetupView
    └─ SettingsView
```

`AppModel` is the root object: `@Observable`, on the main actor, created once. Views read it and
call its methods. It never touches the machine directly.

## Three threads

This is the part to understand first.

**Main actor.** All UI, `AppModel`, rendering and input.

**Emulator thread** (`EmulatorWorker`). The only code that touches the C machine. Others queue a
`MachineCommand`:

- `send` waits until the worker has applied the command, and throws if it failed.
- `post` does not wait. Input and audio settings use it.

The worker replies with `MachineStatus` copies about ten times a second. Every 4 ms it runs the
cycles that have elapsed (`PacingAccumulator`); in warp it runs flat out in small chunks.

**Audio thread.** The `AVAudioSourceNode` render block. It only reads the sample ring into memory
allocated once. It must not block, allocate, lock, log or touch the UI. This is a hard rule.

Video and audio cross threads through the two C objects built for it, wrapped by `FrameExchange` and
`AudioBuffer`. Both outlive any machine, so powering off cannot leave a dangling pointer.

## Follow a feature through

**Power on.** `AppModel.powerOn` re-reads the ROMs (`FirmwareInspector`), stops with a message if one
is missing, then sends `.powerOn`. The worker creates a new `Machine`. A machine exists only while
powered.

**A key press.** `EmulatorView.keyDown` → `InputController` → `KeyboardMapper` (Mac key to C64 keys)
→ `.setInput` → the worker, where `KeyPacer` holds each change long enough for the KERNAL to see it.

**A frame.** The machine publishes to the frame exchange. `DisplayRenderer` copies each
frame it takes and releases it at once, and queues up to two. `draw` shows the oldest queued frame
(a display under 100 Hz also takes frames between draws, so it loses none), copies it into a
texture and draws. The same code serves screenshots.

**Opening a file.** `AppModel.openFile` reads and validates it. For a PRG it power cycles, then
sends `.startProgram`: the worker runs the machine to BASIC's prompt, loads and, unless the file was
dropped on "Load without running" (`OpenMode`), types `RUN`. A D64
or T64 becomes a `MediaImage` (in `Bridge/`) shown by `MediaView`; picking a file there takes the
same path.

**A save state.** `AppModel.saveState` takes a PNG of the picture, asks the worker for the state
bytes (`.saveState`, answered through a `StateSink`) and writes them with `StateStore` on the main
actor: file access never runs on the emulator thread. `loadState` reads and inspects the file
(`StateInfo`), then `.loadState` makes a *new* `Machine` of the state's model, loads it, and swaps
it in only on success. Rewind uses the same calls on a ring of snapshots the worker keeps itself
(`recordHistory`; its length is a setting, 0 turns it off). Export, import and opening a `.c64state`
from Finder go through `StateStore` and `AppModel` (`exportState`, `importState`, `loadStateFile`);
`selectSlot` moves the current slot that the File menu's quick commands use. See
[save-states.md](save-states.md).

**Mouse and paddles.** The pointer is an input device only when a control port is set to it.
`EmulatorView` passes mouse events to `InputController`. For a 1351 mouse, a click captures the
pointer (`setMouseCaptured`, which hides it and freezes its place) and movement goes straight to the
worker as `.moveMouse`, because it is a count, not a state. For paddles, the pointer's place over the
picture becomes `PaddleValues` in `InputState`, and the worker's `applyPaddles` tells the machine
when they change. Buttons are joystick switches either way. A controller's buttons map to switches
through `InputSettings.buttonMap`.

## Making a change

**A new machine action.** Add a case to `MachineCommand`, handle it in `EmulatorWorker.apply`, add a
method to `EmulatorController`, call it from `AppModel`, then add the button or menu item.

**A new C function.** Wrap it in `Bridge/`. Keep imported C types out of views and models where you
can, and turn failures into `CoreError`.

**A new setting.** Add it to `Configuration` with its coding key, to the matching settings struct
with a default, to `ConfigurationStore` if it is a new section, and to `SettingsView`. A missing or
unknown value must mean the default.

## Things that will surprise you

- **Menus and the toolbar must read `emulator.mode`, not `emulator.status`.** Status changes ten
  times a second, and a menu rebuilt that often makes AppKit log warnings or closes before a choice
  can be made. A view that shows the status is a view of its own.
- **The window is fitted to the picture's shape.** `EmulatorView` sizes it around its own view, so
  what is under the picture must keep a fixed height, as `StatusBar` does. Put messages over the
  picture.
- **Saving settings never rewrites the whole file.** `ConfigurationStore` replaces one section and
  keeps keys it does not know. A file it cannot parse is left alone.
- **What the joystick ports get is not always what is held.** The worker applies `Autofire` on
  every tick, in emulated time.
- **Pause in the background resumes only its own pause.** `AppModel.setAppActive` remembers it.
- **Release keys on focus loss.** The key-up events never arrive. See `releaseAll`, which also gives
  back a captured mouse.
- **Accessibility goes on the `NSView`.** SwiftUI's modifiers do not reach a hosted view, so
  `EmulatorView` overrides the `accessibility…` methods itself.
- **The app is not sandboxed**, so recent files are plain paths. Sandboxing would need
  security-scoped bookmarks.
- **AppKit and GameController types stop in `Input/`.** The worker and core see C64 keys and
  joystick switches only.

## Tests

`macos/EmuC64Tests/` is XCTest, hosted in the app.

- Logic is kept in small value types (`KeyboardMapper`, `PacingAccumulator`, `DisplayGeometry`) so
  it can be tested without UI. Follow that when you can.
- `AppModelTests` drives a whole model against `SyntheticFirmware`, a few bytes standing in for a
  KERNAL.
- `PointerInputTests` shows how to test input without a window: call `InputController`'s methods and
  read `state`.
- File tests subclass `TemporaryDirectoryTestCase`, which gives a folder with a space in its name.

SwiftUI previews use `AppModel.preview()`, which has its own temporary data folder.

## Further reading

[architecture.md](architecture.md), [input.md](input.md), [save-states.md](save-states.md), [debugger.md](debugger.md),
[release.md](release.md), [roms.md](roms.md),
[media-formats.md](media-formats.md) and [development.md](development.md).
