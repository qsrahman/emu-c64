import SwiftUI

@main
struct EmuC64App: App {
    @State private var model = AppModel()

    var body: some Scene {
        Window("Emu C64", id: "main") {
            MainWindowView(model: model)
        }
        .commands {
            CommandMenu("Machine") {
                // Disabled until there is a machine to control (Phase 2).
                Group {
                    Button("Power On") {}
                    Button("Reset") {}
                    Button("Pause") {}
                }
                .disabled(true)
            }
        }
    }
}
