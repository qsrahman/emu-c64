import SwiftUI

struct SettingsView: View {
    let model: AppModel

    var body: some View {
        // The macOS 14 form of TabView: `Tab` needs macOS 15.
        TabView {
            MachineSettingsView(model: model)
                .tabItem { Label("Machine", systemImage: "cpu") }
            VideoSettingsView(model: model)
                .tabItem { Label("Video", systemImage: "display") }
            AudioSettingsView(model: model)
                .tabItem { Label("Audio", systemImage: "speaker.wave.2") }
            InputSettingsView(model: model)
                .tabItem { Label("Input", systemImage: "gamecontroller") }
            FirmwareManagerView(model: model)
                .tabItem { Label("Firmware", systemImage: "memorychip") }
            DiagnosticsView(model: model)
                .tabItem { Label("Diagnostics", systemImage: "stethoscope") }
        }
        .scenePadding()
        .frame(width: 720, height: 640)
    }
}

private struct MachineSettingsView: View {
    let model: AppModel

    var body: some View {
        Form {
            Picker("Video standard", selection: binding(\.isNTSC)) {
                Text("PAL").tag(false)
                Text("NTSC").tag(true)
            }
            Picker("SID model", selection: binding(\.is8580)) {
                Text("6581").tag(false)
                Text("8580").tag(true)
            }
            Toggle(
                "1541 disk drive",
                isOn: Binding(
                    get: { model.driveEnabled }, set: { model.setDriveEnabled($0) })
            )
            .disabled(!model.driveROMUsable)
            if !model.driveROMUsable {
                Text("The drive needs the 1541 ROM (16 KiB). Choose it under Firmware.")
                    .foregroundStyle(.secondary)
            }
            Text("These apply at the next power on.")
                .foregroundStyle(.secondary)
            Button("Power Cycle Now") {
                Task { await model.powerCycle() }
            }
            .disabled(!model.emulator.mode.powered)
            Toggle(
                "Warp while the drive motor runs",
                isOn: Binding(
                    get: { model.warpsOnDriveMotor },
                    set: { model.setWarpsOnDriveMotor($0) }))
            Text("Speeds up loading. Turn it off if a game keeps the motor running.")
                .foregroundStyle(.secondary)
            Toggle(
                "Pause while in the background",
                isOn: Binding(
                    get: { model.pausesInBackground },
                    set: { model.setPausesInBackground($0) }))
            Picker(
                "Speed",
                selection: Binding(
                    get: { model.speedPercent }, set: { model.setSpeedPercent($0) })
            ) {
                ForEach(AppModel.speedChoices, id: \.self) { Text("\($0)%").tag($0) }
            }
            Text("Sound is higher or lower with the speed. Warp Speed overrides this.")
                .foregroundStyle(.secondary)
            Picker(
                "Rewind history",
                selection: Binding(
                    get: { model.rewindSeconds }, set: { model.setRewindSeconds($0) })
            ) {
                ForEach(AppModel.rewindChoices, id: \.self) {
                    Text($0 == 0 ? "Off" : "\($0) seconds").tag($0)
                }
            }
            Text("Each second kept takes about 70 KB of memory.")
                .foregroundStyle(.secondary)
        }
        .formStyle(.grouped)
    }

    private func binding(_ path: WritableKeyPath<MachineModel, Bool>) -> Binding<Bool> {
        Binding(
            get: { model.machineModel[keyPath: path] },
            set: { value in
                var machine = model.machineModel
                machine[keyPath: path] = value
                model.setMachineModel(machine)
            })
    }
}

private struct VideoSettingsView: View {
    let model: AppModel

    var body: some View {
        Form {
            Picker("Palette", selection: binding(\.palette)) {
                ForEach(PaletteChoice.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            Picker("Border", selection: binding(\.border)) {
                ForEach(BorderChoice.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            Toggle("Scale by whole numbers only", isOn: binding(\.integerScaling))
            Toggle("Smooth pixels", isOn: binding(\.smoothing))
            Picker("Screen effect", selection: binding(\.effect)) {
                ForEach(CRTEffect.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            Slider(value: binding(\.effectStrength), in: DisplaySettings.strengthRange) {
                Text("Effect strength")
            }
            .disabled(model.settings.effect == .off)
        }
        .formStyle(.grouped)
    }

    private func binding<Value>(
        _ path: WritableKeyPath<DisplaySettings, Value>
    ) -> Binding<Value> {
        Binding(
            get: { model.settings[keyPath: path] },
            set: { value in
                var settings = model.settings
                settings[keyPath: path] = value
                model.setSettings(settings)
            })
    }
}

private struct AudioSettingsView: View {
    let model: AppModel

    var body: some View {
        Form {
            Toggle("Sound", isOn: binding(\.enabled))
            Toggle("Mute", isOn: binding(\.muted))
            Slider(value: binding(\.volume), in: 0...1) {
                Text("Volume")
            }
            if let problem = model.audioProblem {
                Label(problem, systemImage: "exclamationmark.triangle")
            }
            Section("Listen to voices") {
                ForEach(0..<3, id: \.self) { voice in
                    Toggle(
                        "Voice \(voice + 1)",
                        isOn: Binding(
                            get: { model.mutedVoices & (1 << voice) == 0 },
                            set: { model.setVoice(voice, muted: !$0) }))
                }
            }
        }
        .formStyle(.grouped)
    }

    private func binding<Value>(_ path: WritableKeyPath<AudioSettings, Value>) -> Binding<Value> {
        Binding(
            get: { model.audioSettings[keyPath: path] },
            set: { value in
                var settings = model.audioSettings
                settings[keyPath: path] = value
                model.setAudioSettings(settings)
            })
    }
}

private struct InputSettingsView: View {
    let model: AppModel

    var body: some View {
        Form {
            Picker("Keyboard mapping", selection: binding(\.profile)) {
                ForEach(KeyboardProfile.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            Text(
                "Symbolic types the character on your key. Positional puts keys where a C64 has "
                    + "them. Control is CTRL, Option is the Commodore key, Esc is RUN/STOP and "
                    + "Page Up or F9 is RESTORE."
            )
            .foregroundStyle(.secondary)
            Picker("Control port 1", selection: binding(\.port1)) {
                ForEach(PortDevice.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            Picker("Control port 2", selection: binding(\.port2)) {
                ForEach(PortDevice.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            Button("Swap Ports") { model.swapJoystickPorts() }
            Toggle("Reverse the paddles", isOn: binding(\.paddlesReversed))
            Slider(value: binding(\.deadZone), in: 0.05...0.95) {
                Text("Stick dead zone")
            }
            Picker("Keyboard joystick keys", selection: binding(\.keyboardJoystick)) {
                ForEach(KeyboardJoystickLayout.allCases, id: \.self) { Text($0.title).tag($0) }
            }
            ForEach(PadButton.allCases, id: \.self) { button in
                Picker(button.title, selection: buttonBinding(button)) {
                    ForEach(PadAction.allCases, id: \.self) { Text($0.title).tag($0) }
                }
            }
            Toggle("Autofire while fire is held", isOn: binding(\.autofire))
            Stepper(value: binding(\.autofireRate), in: InputSettings.autofireRates) {
                Text("Autofire: \(model.inputSettings.autofireRate) shots a second")
            }
            .disabled(!model.inputSettings.autofire)
        }
        .formStyle(.grouped)
    }

    private func buttonBinding(_ button: PadButton) -> Binding<PadAction> {
        Binding(
            get: { model.inputSettings.buttonMap[button] ?? .none },
            set: { action in
                var settings = model.inputSettings
                settings.buttonMap[button] = action == .none ? nil : action
                model.setInputSettings(settings)
            })
    }

    private func binding<Value>(_ path: WritableKeyPath<InputSettings, Value>) -> Binding<Value> {
        Binding(
            get: { model.inputSettings[keyPath: path] },
            set: { value in
                var settings = model.inputSettings
                settings[keyPath: path] = value
                model.setInputSettings(settings)
            })
    }
}

private struct DiagnosticsView: View {
    let model: AppModel

    var body: some View {
        let status = model.emulator.status
        Form {
            LabeledContent("Data folder", value: model.dataDirectory?.path ?? "unavailable")
            LabeledContent("ROM folder", value: model.romDirectory?.path ?? "unavailable")
            LabeledContent("Core version", value: model.emulator.core.version)
            LabeledContent("Program counter", value: String(format: "$%04X", status.pc))
            LabeledContent("Cycles", value: status.cycles.formatted())
            LabeledContent("Times fell behind", value: status.catchUps.formatted())
            if let renderer = model.renderer {
                LabeledContent("Frames shown", value: renderer.framesShown.formatted())
                LabeledContent("Frames skipped", value: renderer.framesSkipped.formatted())
                LabeledContent("Pictures put off", value: renderer.drawsPutOff.formatted())
            }
            LabeledContent("Audio underruns", value: model.audioBuffer.stats.underruns.formatted())
            LabeledContent("Audio overruns", value: model.audioBuffer.stats.overruns.formatted())
            LabeledContent("Audio samples waiting", value: model.audioBuffer.available.formatted())
            if status.drive.attached {
                LabeledContent(
                    "Drive program counter", value: String(format: "$%04X", status.drive.pc))
                LabeledContent("Drive cycles", value: status.drive.cycles.formatted())
                LabeledContent("Drive head", value: driveHead(status.drive))
            }
        }
        .formStyle(.grouped)
        .textSelection(.enabled)
    }
}

extension DiagnosticsView {
    fileprivate func driveHead(_ drive: DriveStatus) -> String {
        let track = drive.track > 0 ? "track \(drive.track)" : "between tracks"
        let disk = !drive.hasDisk ? "no disk" : drive.writeProtected ? "protected" : "writable"
        return "\(track), motor \(drive.motor ? "on" : "off"), \(disk)"
    }
}

#if DEBUG
    #Preview("Settings") {
        SettingsView(model: .preview())
    }
#endif
