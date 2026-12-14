import SwiftUI

struct MainWindowView: View {
    @Bindable var model: AppModel

    var body: some View {
        let status = model.emulator.status
        VStack(spacing: 0) {
            EmulatorDisplayContainer(model: model)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(.black)

            ForEach(problems, id: \.self) { problem in
                Label(problem, systemImage: "exclamationmark.triangle")
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.horizontal, 10)
                    .padding(.top, 6)
            }
            HStack {
                Text(summary(of: status))
                Spacer()
                if let screenshot = model.lastScreenshot {
                    Button("Show Screenshot") {
                        NSWorkspace.shared.activateFileViewerSelecting([screenshot])
                    }
                    .buttonStyle(.link)
                }
            }
            .font(.callout)
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
        }
        .frame(minWidth: 640, minHeight: 520)
        .toolbar { toolbar(for: status) }
        .sheet(isPresented: $model.showingSetup) {
            FirmwareSetupView(model: model)
        }
    }

    private var problems: [String] {
        var problems = model.diagnostics
        if let audio = model.audioProblem {
            problems.append(audio)
        }
        if let error = model.actionError {
            problems.append(error)
        } else if !model.missingFirmware.isEmpty {
            let names = model.missingFirmware.map(\.role.title).joined(separator: ", ")
            problems.append("Firmware needed: \(names). Choose Machine > Set Up Firmware.")
        }
        return problems
    }

    private func summary(of status: MachineStatus) -> String {
        guard status.powered else { return "Off" }
        let state = status.jammed ? "Halted" : status.paused ? "Paused" : "Running"
        let standard = model.renderer?.isNTSC == true ? "NTSC" : "PAL"
        let warp = status.warp ? ", warp" : ""
        let behind = status.catchUps > 0 ? ", fell behind \(status.catchUps) times" : ""
        return "\(state), \(standard), \(status.speed)% speed\(warp)\(behind)"
    }

    @ToolbarContentBuilder
    private func toolbar(for status: MachineStatus) -> some ToolbarContent {
        ToolbarItemGroup {
            Button(status.powered ? "Power Off" : "Power On", systemImage: "power") {
                Task { status.powered ? await model.powerOff() : await model.powerOn() }
            }
            .help(status.powered ? "Power off" : "Power on")
            Button("Soft Reset", systemImage: "arrow.counterclockwise") {
                Task { await model.reset() }
            }
            .help("Soft reset")
            .disabled(!status.powered)
            Button(
                status.paused ? "Resume" : "Pause",
                systemImage: status.paused ? "play" : "pause"
            ) {
                Task { await model.togglePause() }
            }
            .help(status.paused ? "Resume" : "Pause")
            .disabled(!status.powered)
            Button("Warp Speed", systemImage: status.warp ? "forward.fill" : "forward") {
                Task { await model.toggleWarp() }
            }
            .help(status.warp ? "Return to normal speed" : "Run as fast as possible")
            Button("Screenshot", systemImage: "camera") {
                model.saveScreenshot()
            }
            .help("Save a screenshot")
            .disabled(!status.powered)
            SettingsLink {
                Label("Settings", systemImage: "gearshape")
            }
            .help("Settings")
        }
    }
}

#if DEBUG
    #Preview("Main window") {
        MainWindowView(model: .preview())
    }
#endif
