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
            CommandMenu("Machine") {
                MachineCommands(model: model)
            }
        }
    }
}
