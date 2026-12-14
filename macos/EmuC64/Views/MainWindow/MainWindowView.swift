import SwiftUI

struct MainWindowView: View {
    @Bindable var model: AppModel

    var body: some View {
        let status = model.emulator.status
        VStack(spacing: 0) {
            EmulatorDisplayContainer(renderer: model.renderer, message: message(for: status))
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(.black)

            VStack(alignment: .leading, spacing: 4) {
                ForEach(problems, id: \.self) { problem in
                    Label(problem, systemImage: "exclamationmark.triangle")
                }
                LabeledContent("Data", value: model.dataDirectory?.path ?? "unavailable")
                LabeledContent("ROMs", value: model.romDirectory?.path ?? "unavailable")
                LabeledContent("Machine", value: summary(of: status))
                LabeledContent("Core", value: model.emulator.core.version)
            }
            .textSelection(.enabled)
            .font(.callout)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(10)
        }
        .frame(minWidth: 640, minHeight: 520)
        .toolbar { toolbar(for: status) }
        .sheet(isPresented: $model.showingFirmware) {
            FirmwareManagerView(model: model)
        }
    }

    private var problems: [String] {
        var problems = model.diagnostics
        if let error = model.actionError {
            problems.append(error)
        }
        let missing = model.firmware.filter { $0.role.isRequired && !$0.isUsable }
        if !missing.isEmpty && model.actionError == nil {
            let names = missing.map(\.role.title).joined(separator: ", ")
            problems.append("Firmware needed: \(names). Open Machine > Firmware.")
        }
        return problems
    }

    private func message(for status: MachineStatus) -> String {
        if !status.powered {
            "Powered off"
        } else if status.jammed {
            "The CPU is halted. Reset to continue."
        } else if status.paused {
            "Paused"
        } else {
            "Running. There is no picture until Phase 3."
        }
    }

    private func summary(of status: MachineStatus) -> String {
        guard status.powered else { return "off" }
        let state = status.jammed ? "halted" : status.paused ? "paused" : "running"
        let pc = String(format: "$%04X", status.pc)
        let behind = status.catchUps > 0 ? ", fell behind \(status.catchUps) times" : ""
        return "\(state), PC \(pc), \(status.speed)% speed\(behind)"
    }

    @ToolbarContentBuilder
    private func toolbar(for status: MachineStatus) -> some ToolbarContent {
        ToolbarItemGroup {
            Button(status.powered ? "Power Off" : "Power On", systemImage: "power") {
                Task { status.powered ? await model.powerOff() : await model.powerOn() }
            }
            .help(status.powered ? "Power off" : "Power on")
            Button("Reset", systemImage: "arrow.counterclockwise") {
                Task { await model.reset() }
            }
            .help("Reset")
            .disabled(!status.powered)
            Button(
                status.paused ? "Resume" : "Pause",
                systemImage: status.paused ? "play" : "pause"
            ) {
                Task { await model.togglePause() }
            }
            .help(status.paused ? "Resume" : "Pause")
            .disabled(!status.powered)
            Button("Firmware", systemImage: "memorychip") {
                model.showingFirmware = true
            }
            .help("Firmware ROMs")
        }
    }
}
