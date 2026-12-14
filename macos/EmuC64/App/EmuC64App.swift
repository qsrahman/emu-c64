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
                    model.emulator.shutdown()
                }
        }
        .commands {
            CommandGroup(replacing: .saveItem) {
                Button("Save Screenshot") { model.saveScreenshot() }
                    .keyboardShortcut("s")
                    .disabled(!model.emulator.status.powered)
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
