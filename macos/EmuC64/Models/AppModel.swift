import Foundation
import Observation

@MainActor
@Observable
final class AppModel {
    /// nil without Metal. Owned here so it is created once, however often views are rebuilt.
    let renderer = DisplayRenderer()
    let emulator = EmulatorController()

    private(set) var dataDirectory: URL?
    private(set) var configuration = Configuration.default
    private(set) var firmware: [FirmwareReport] = []
    /// Problems found at startup.
    private(set) var diagnostics: [String] = []
    /// Why the last action failed.
    private(set) var actionError: String?
    var showingFirmware = false

    /// Prepares the data directory and loads the configuration. Problems become diagnostics: the
    /// app always opens.
    init(
        environment: [String: String] = ProcessInfo.processInfo.environment,
        applicationSupport: URL = .applicationSupportDirectory
    ) {
        do {
            let directory = try DataDirectory.prepare(
                environment: environment, applicationSupport: applicationSupport)
            let loaded = ConfigurationStore.load(from: directory.url)
            dataDirectory = directory.url
            configuration = loaded.configuration
            diagnostics = directory.diagnostics + [loaded.diagnostic].compactMap(\.self)
        } catch {
            diagnostics = ["Could not prepare the data directory: \(error.localizedDescription)"]
        }
        // The window shows these; the log is for reports from users.
        for diagnostic in diagnostics {
            Log.app.warning("\(diagnostic, privacy: .public)")
        }
        refreshFirmware()
    }

    // MARK: Firmware

    private var firmwarePaths: FirmwarePaths? {
        dataDirectory.map { FirmwarePaths(dataDirectory: $0, paths: configuration.paths) }
    }

    var romDirectory: URL? { firmwarePaths?.romDirectory }

    /// Re-reads every image and returns the usable ones.
    @discardableResult
    func refreshFirmware() -> [FirmwareImage] {
        guard let paths = firmwarePaths else {
            firmware = []
            return []
        }
        let inspected = FirmwareRole.allCases.map {
            FirmwareInspector.inspect($0, at: paths.url(for: $0))
        }
        firmware = inspected.map(\.report)
        return inspected.compactMap(\.image)
    }

    /// nil restores the default.
    func setROMDirectory(_ url: URL?) {
        updatePaths { $0.romDirectory = url?.path }
    }

    /// nil restores the default.
    func setROMFile(_ url: URL?, for role: FirmwareRole) {
        updatePaths { paths in
            switch role {
            case .basic: paths.basicROM = url?.path
            case .kernal: paths.kernalROM = url?.path
            case .chargen: paths.chargenROM = url?.path
            case .drive1541: paths.drive1541ROM = url?.path
            }
        }
    }

    private func updatePaths(_ change: (inout Configuration.Paths) -> Void) {
        guard let dataDirectory else { return }
        var paths = configuration.paths ?? Configuration.Paths()
        change(&paths)
        do {
            try ConfigurationStore.save(paths: paths, to: dataDirectory)
            configuration.paths = paths
            actionError = nil
        } catch {
            report(error)
        }
        refreshFirmware()
    }

    // MARK: Machine

    /// Loads the firmware afresh and starts the machine, or says which images are missing.
    func powerOn() async {
        let images = refreshFirmware()
        let problems = firmware.filter { $0.role.isRequired && !$0.isUsable }
        guard dataDirectory != nil, problems.isEmpty else {
            let list = problems.map { report in
                let reason =
                    if case .invalid(let why) = report.status { why } else { "missing" }
                return "\(report.role.title) ROM \(reason): \(report.url.path)"
            }
            actionError =
                list.isEmpty
                ? "There is no data directory to load firmware from"
                : "Cannot power on. " + list.joined(separator: "; ")
            return
        }
        await perform {
            try await emulator.powerOn(
                model: MachineModel(configuration.machine), images: images)
        }
    }

    func powerOff() async {
        await perform { try await emulator.powerOff() }
    }

    func reset() async {
        await perform { try await emulator.reset() }
    }

    func togglePause() async {
        await perform { try await emulator.setPaused(!emulator.status.paused) }
    }

    private func perform(_ action: () async throws -> Void) async {
        do {
            try await action()
            actionError = nil
        } catch {
            report(error)
        }
    }

    private func report(_ error: Error) {
        actionError = error.localizedDescription
        Log.app.error("\(error.localizedDescription, privacy: .public)")
    }
}
