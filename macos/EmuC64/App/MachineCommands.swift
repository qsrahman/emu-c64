import SwiftUI

struct MachineCommands: View {
    let model: AppModel
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        let status = model.emulator.mode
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
        Button("Rewind") {
            Task { await model.rewind() }
        }
        .keyboardShortcut("z", modifiers: [.command, .option])
        .disabled(!status.powered || model.rewindSeconds == 0)
        Toggle(
            "Warp Speed",
            isOn: Binding(get: { status.warp }, set: { _ in Task { await model.toggleWarp() } })
        )
        .keyboardShortcut("w", modifiers: [.command, .control])
        Picker(
            "Speed",
            selection: Binding(get: { model.speedPercent }, set: { model.setSpeedPercent($0) })
        ) {
            ForEach(AppModel.speedChoices, id: \.self) { Text("\($0)%").tag($0) }
        }
        Toggle(
            "Mute",
            isOn: Binding(get: { model.audioSettings.muted }, set: { _ in model.toggleMute() })
        )
        .keyboardShortcut("m", modifiers: [.command, .control])
        Divider()
        Button("Type Clipboard Text") {
            if let text = NSPasteboard.general.string(forType: .string) {
                model.type(text)
            }
        }
        .keyboardShortcut("v", modifiers: [.command, .shift])
        .disabled(!status.powered)
        Button("Release Mouse") {
            model.input.setMouseCaptured(false)
        }
        .keyboardShortcut("g", modifiers: [.command, .control])
        Button("Swap Joystick Ports") {
            model.swapJoystickPorts()
        }
        .keyboardShortcut("j", modifiers: [.command, .shift])
        Button("Show Keyboard") {
            openWindow(id: "keyboard")
        }
        .keyboardShortcut("k", modifiers: [.command, .shift])
        Divider()
        Button("Set Up Firmware…") {
            model.showingSetup = true
        }
    }
}
