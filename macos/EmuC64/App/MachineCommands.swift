import SwiftUI

struct MachineCommands: View {
    let model: AppModel

    var body: some View {
        let status = model.emulator.status
        Button(status.powered ? "Power Off" : "Power On") {
            Task { status.powered ? await model.powerOff() : await model.powerOn() }
        }
        .keyboardShortcut("p", modifiers: [.command, .shift])
        Button("Power Cycle") {
            Task { await model.powerCycle() }
        }
        .keyboardShortcut("r", modifiers: [.command, .option])
        .disabled(!status.powered)
        Button("Soft Reset") {
            Task { await model.reset() }
        }
        .keyboardShortcut("r", modifiers: [.command, .shift])
        .disabled(!status.powered)
        Divider()
        Button(status.paused ? "Resume" : "Pause") {
            Task { await model.togglePause() }
        }
        .keyboardShortcut(".", modifiers: [.command, .shift])
        .disabled(!status.powered)
        Toggle(
            "Warp Speed",
            isOn: Binding(get: { status.warp }, set: { _ in Task { await model.toggleWarp() } })
        )
        .keyboardShortcut("w", modifiers: [.command, .control])
        Divider()
        Button("Set Up Firmware…") {
            model.showingSetup = true
        }
    }
}
