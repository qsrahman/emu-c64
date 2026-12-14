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
            Text("These apply at the next power on. There is no sound until Phase 5.")
                .foregroundStyle(.secondary)
            Button("Power Cycle Now") {
                Task { await model.powerCycle() }
            }
            .disabled(!model.emulator.status.powered)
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
            Toggle("Scanlines", isOn: binding(\.scanlines))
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
        }
        .formStyle(.grouped)
        .textSelection(.enabled)
    }
}
