import SwiftUI

@main
struct EmuC64App: App {
    @State private var model: AppModel
    @State private var placer = WindowPlacer()

    init() {
        // AppKit would take a file on the command line for a document to open, and with one the
        // window does not appear unless the user started the app, as from a script or a task. The
        // file is opened from the launch arguments instead.
        UserDefaults.standard.register(defaults: ["NSTreatUnknownArgumentsAsOpen": "NO"])
        _model = State(initialValue: AppModel(launch: LaunchArguments.fromProcess()))
    }

    var body: some Scene {
        Window("Emu C64", id: "main") {
            MainWindowView(model: model)
                .onReceive(
                    NotificationCenter.default.publisher(
                        for: NSApplication.willTerminateNotification)
                ) { _ in
                    NSApplication.shared.windows.forEach(WindowPlacer.excludeFromRestoration)
                    model.shutdown()
                }
                // Closing the emulator's window quits, whatever other windows are open.
                .onReceive(
                    NotificationCenter.default.publisher(for: NSWindow.willCloseNotification)
                ) { notification in
                    guard let window = notification.object as? NSWindow else { return }
                    placer.windowWillClose(window)
                    if window.identifier?.rawValue == "main" {
                        NSApplication.shared.terminate(nil)
                    }
                }
                .onReceive(
                    NotificationCenter.default.publisher(for: NSWindow.didBecomeKeyNotification)
                ) { notification in
                    if let window = notification.object as? NSWindow {
                        placer.windowBecameKey(window)
                    }
                }
                .onReceive(
                    NotificationCenter.default.publisher(
                        for: NSApplication.didResignActiveNotification)
                ) { _ in
                    Task { await model.setAppActive(false) }
                }
                .onReceive(
                    NotificationCenter.default.publisher(
                        for: NSApplication.didBecomeActiveNotification)
                ) { _ in
                    Task { await model.setAppActive(true) }
                }
        }
        .commands {
            CommandGroup(replacing: .newItem) {
                Button("Open…") { model.showingOpenProgram = true }
                    .keyboardShortcut("o")
                Menu("Open Recent") {
                    ForEach(model.recentPrograms, id: \.self) { url in
                        Button(url.lastPathComponent) {
                            Task { await model.openFile(url) }
                        }
                    }
                    Divider()
                    Button("Clear Menu") { model.clearRecentPrograms() }
                }
                .disabled(model.recentPrograms.isEmpty)
                Divider()
                ShowMediaButton()
                Button("Eject") { model.ejectMedia() }
                    .disabled(model.media == nil)
            }
            CommandGroup(replacing: .saveItem) {
                Button("Save Screenshot") { model.saveScreenshot() }
                    .keyboardShortcut("s")
                    .disabled(!model.emulator.mode.powered)
                Button("Copy Screenshot") { model.copyScreenshot() }
                    .keyboardShortcut("c", modifiers: [.command, .shift])
                    .disabled(!model.emulator.mode.powered)
                Divider()
                Button("Quick Save") { Task { await model.saveState() } }
                    .keyboardShortcut("s", modifiers: [.command, .option])
                    .disabled(!model.emulator.mode.powered)
                Button("Quick Load") { Task { await model.loadState() } }
                    .keyboardShortcut("l", modifiers: [.command, .option])
                    .disabled(model.stateEntries[.quick]?.info == nil)
                Button("Save to \(model.currentSlot.title)") {
                    Task { await model.saveState(to: model.currentSlot) }
                }
                .keyboardShortcut("s", modifiers: [.command, .option, .shift])
                .disabled(!model.emulator.mode.powered)
                Button("Load from \(model.currentSlot.title)") {
                    Task { await model.loadState(from: model.currentSlot) }
                }
                .keyboardShortcut("l", modifiers: [.command, .option, .shift])
                .disabled(model.stateEntries[model.currentSlot]?.info == nil)
                Button("Next Slot") { model.selectSlot(offset: 1) }
                    .keyboardShortcut("]", modifiers: [.command, .option])
                Button("Previous Slot") { model.selectSlot(offset: -1) }
                    .keyboardShortcut("[", modifiers: [.command, .option])
                ShowStatesButton()
                Divider()
                Button("Show Last Screenshot") {
                    if let screenshot = model.lastScreenshot {
                        NSWorkspace.shared.activateFileViewerSelecting([screenshot])
                    }
                }
                .disabled(model.lastScreenshot == nil)
            }
            CommandMenu("Machine") {
                MachineCommands(model: model)
            }
            CommandMenu("Drive") {
                DriveCommands(model: model)
            }
            CommandMenu("Debug") {
                DebugCommands(model: model)
            }
        }

        Window("Media", id: "media") {
            MediaView(model: model)
        }
        .defaultSize(width: 360, height: 440)

        Window("Save States", id: "states") {
            SaveStatesView(model: model)
        }
        .defaultSize(width: 720, height: 560)

        Window("Debugger", id: "debugger") {
            DebuggerView(debugger: model.debugger)
        }
        .defaultSize(width: 1000, height: 640)

        Window("Keyboard", id: "keyboard") {
            VirtualKeyboardView(input: model.input)
        }
        .windowResizability(.contentSize)

        Settings {
            SettingsView(model: model)
        }
    }
}

private struct DebugCommands: View {
    let model: AppModel
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        let powered = model.emulator.mode.powered
        Button("Show Debugger") { openWindow(id: "debugger") }
            .keyboardShortcut("d", modifiers: [.command, .option])
        Divider()
        Button("Step") { Task { await model.debugger.step(.instruction) } }
            .keyboardShortcut("'")
            .disabled(!powered)
        Button("Step Over") { Task { await model.debugger.step(.over) } }
            .keyboardShortcut("'", modifiers: [.command, .shift])
            .disabled(!powered)
        Button("Step Out") { Task { await model.debugger.step(.out) } }
            .keyboardShortcut("'", modifiers: [.command, .option, .shift])
            .disabled(!powered)
        Button("Step Cycle") { Task { await model.debugger.step(.cycle) } }
            .keyboardShortcut("'", modifiers: [.command, .option])
            .disabled(!powered)
        Button("Advance Frame") { Task { await model.debugger.step(.frame) } }
            .keyboardShortcut("'", modifiers: [.command, .control])
            .disabled(!powered)
        Divider()
        Toggle(
            "Bus Overlay",
            isOn: Binding(
                get: { model.emulator.busOverlay }, set: { model.emulator.setBusOverlay($0) }))
    }
}

private struct ShowStatesButton: View {
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        Button("Save States…") { openWindow(id: "states") }
    }
}

/// A view of its own, because `openWindow` comes from the environment.
private struct ShowMediaButton: View {
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        Button("Show Media") { openWindow(id: "media") }
    }
}
