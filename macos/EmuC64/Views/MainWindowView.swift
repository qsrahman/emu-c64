import SwiftUI
import UniformTypeIdentifiers

struct MainWindowView: View {
    @Bindable var model: AppModel
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        // `mode`, not `status`: the toolbar must not be rebuilt while one of its menus is open.
        let mode = model.emulator.mode
        VStack(spacing: 0) {
            EmulatorDisplayContainer(model: model)
                .background(.black)
                .overlay(alignment: .bottom) { ProblemList(model: model) }
                .overlay(alignment: .top) {
                    if let notice = model.stateNotice {
                        Text(notice)
                            .font(.callout)
                            .padding(.horizontal, 12)
                            .padding(.vertical, 6)
                            // Over the picture, whatever its colors: dark and opaque enough to read.
                            .foregroundStyle(.white)
                            .background(.black.opacity(0.8), in: .capsule)
                            .padding(.top, 10)
                            .transition(.opacity)
                            .accessibilityAddTraits(.updatesFrequently)
                    }
                }
                .animation(.default, value: model.stateNotice)
            StatusBar(model: model)
        }
        // The notice disappears after two seconds, so VoiceOver is told of it.
        .onChange(of: model.stateNotice) { _, notice in
            if let notice { AccessibilityNotification.Announcement(notice).post() }
        }
        .frame(minWidth: 560, minHeight: 420)
        .task { await model.performStartup() }
        .alert(
            "Launch arguments",
            isPresented: Binding(
                get: { !model.launchProblems.isEmpty },
                set: { if !$0 { model.dismissLaunchProblems() } })
        ) {
            Button("OK") {}
        } message: {
            Text(
                model.launchProblems.joined(separator: "\n")
                    + "\n\nThe app started without them. Run it with --help for the options.")
        }
        .fileDrop { url, mode in
            Task { await model.openFile(url, mode: mode) }
        }
        // A file opened from Finder, or dropped on the Dock icon. Handed over by a script or an
        // editor's task, macOS may not bring the app forward, so it does that itself.
        .onOpenURL { url in
            NSApp.activate()
            Task { await model.openFile(url) }
        }
        .onChange(of: model.mediaMounts) { openWindow(id: "media") }
        // Any file can be chosen: few Macs know these types, and the check is ours anyway.
        .fileImporter(
            isPresented: $model.showingOpenProgram, allowedContentTypes: [.data]
        ) { result in
            if case .success(let url) = result {
                Task { await model.openFile(url) }
            }
        }
        .fileImporter(
            isPresented: $model.showingInsertDisk, allowedContentTypes: [.data],
            allowsMultipleSelection: true
        ) { result in
            if case .success(let urls) = result {
                Task { await model.insertDisks(urls) }
            }
        }
        .alert(
            "Open",
            isPresented: Binding(
                get: { model.programNotice != nil },
                set: {
                    if !$0 {
                        model.programNotice = nil
                        model.programStart = nil
                    }
                }),
            presenting: model.programNotice
        ) { _ in
            // Read now: the alert has cleared both by the time the button's task runs.
            if let start = model.programStart {
                Button(String(format: "Start at $%04X", start.address)) {
                    Task { await model.startLoadedProgram(start) }
                }
                Button("Not Now", role: .cancel) {}
            } else {
                Button("OK") {}
            }
        } message: {
            Text($0)
        }
        .toolbar { toolbar(for: mode) }
        .sheet(isPresented: $model.showingSetup) {
            FirmwareSetupView(model: model)
        }
    }

    @ToolbarContentBuilder
    private func toolbar(for status: MachineMode) -> some ToolbarContent {
        ToolbarItemGroup {
            Button("Open…", systemImage: "folder") { model.showingOpenProgram = true }
                .help("Open a program, disk, tape archive or save state")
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
            Menu("Speed", systemImage: "speedometer") {
                Picker(
                    "Speed",
                    selection: Binding(
                        get: { model.speedPercent }, set: { model.setSpeedPercent($0) })
                ) {
                    ForEach(AppModel.speedChoices, id: \.self) { Text("\($0)%").tag($0) }
                }
                .pickerStyle(.inline)
            }
            .help("Speed: \(model.speedPercent)% of a real C64")
            Button("Screenshot", systemImage: "camera") {
                model.saveScreenshot()
            }
            .help("Save a screenshot")
            .disabled(!status.powered)
            Button("Debugger", systemImage: "ladybug") { openWindow(id: "debugger") }
                .help("Show the debugger")
            SettingsLink {
                Label("Settings", systemImage: "gearshape")
            }
            .help("Settings")
        }
    }
}

/// What is wrong, over the bottom of the picture. It reads the status, so it is a view of its own.
private struct ProblemList: View {
    let model: AppModel

    var body: some View {
        let problems = problems
        if !problems.isEmpty {
            VStack(alignment: .leading, spacing: 6) {
                ForEach(problems, id: \.self) { problem in
                    HStack(alignment: .firstTextBaseline) {
                        Label(problem, systemImage: "exclamationmark.triangle")
                            .textSelection(.enabled)
                        // What an action reported can be put away; the rest lasts while it is true.
                        if problem == model.actionError {
                            Spacer()
                            Button("Dismiss", systemImage: "xmark") { model.dismissActionError() }
                                .labelStyle(.iconOnly)
                                .buttonStyle(.borderless)
                                .help("Dismiss")
                        }
                    }
                }
                if !model.missingFirmware.isEmpty {
                    Button("Set Up Firmware…") { model.showingSetup = true }
                }
            }
            .font(.callout)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(10)
            .background(.regularMaterial)
        }
    }

    private var problems: [String] {
        var problems = model.diagnostics
        if let audio = model.audioProblem {
            problems.append(audio)
        }
        if let error = model.emulator.status.diskError {
            problems.append(error)
        }
        if model.driveEnabled && !model.driveROMUsable {
            problems.append(
                "The disk drive is on, but the 1541 ROM is missing or the wrong size. "
                    + "Choose Machine > Set Up Firmware.")
        }
        if let error = model.actionError {
            problems.append(error)
        } else if !model.missingFirmware.isEmpty {
            let names = model.missingFirmware.map(\.role.title).joined(separator: ", ")
            problems.append("To start, add your ROM files: \(names).")
        }
        return problems
    }
}

#if DEBUG
    #Preview("Main window") {
        MainWindowView(model: .preview())
    }
#endif
