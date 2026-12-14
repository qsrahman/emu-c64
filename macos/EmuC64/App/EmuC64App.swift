import SwiftUI

@main
struct EmuC64App: App {
    @State private var model = AppModel()

    var body: some Scene {
        Window("Emu C64", id: "main") {
            MainWindowView(model: model)
                .onReceive(
                    NotificationCenter.default.publisher(
                        for: NSApplication.willTerminateNotification)
                ) { _ in
                    model.shutdown()
                }
        }
        .commands {
            CommandGroup(replacing: .newItem) {
                Button("Open Program…") { model.showingOpenProgram = true }
                    .keyboardShortcut("o")
                Menu("Open Recent") {
                    ForEach(model.recentPrograms, id: \.self) { url in
                        Button(url.lastPathComponent) {
                            Task { await model.openProgram(url) }
                        }
                    }
                    Divider()
                    Button("Clear Menu") { model.clearRecentPrograms() }
                }
                .disabled(model.recentPrograms.isEmpty)
            }
            CommandGroup(replacing: .saveItem) {
                Button("Save Screenshot") { model.saveScreenshot() }
                    .keyboardShortcut("s")
                    .disabled(!model.emulator.mode.powered)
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
        }

        Window("Keyboard", id: "keyboard") {
            VirtualKeyboardView(input: model.input)
        }
        .windowResizability(.contentSize)

        Settings {
            SettingsView(model: model)
        }
    }
}
