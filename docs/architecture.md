# Architecture

[SPECS.md](../SPECS.md) section 5 describes the target. This is what exists after Phase 0.

```text
EmuC64App ─ AppModel ─ EmulatorController ─ CoreInfo ──▶ C64Core (C17)
    │           └─ DataDirectory, ConfigurationStore, FirmwarePaths
    └─ MainWindowView ─ EmulatorDisplayContainer ─ MetalDisplayView ─ DisplayRenderer
```

- `AppModel` prepares the data directory and configuration once, on the main actor. Problems are
  shown in the window and logged; the app still opens.
- `EmulatorController` is a placeholder. It owns no machine and no worker thread.
- `DisplayRenderer` clears the view. It draws only when the view is invalidated.

The C API is three identification functions, documented in [c-api.md](c-api.md).
