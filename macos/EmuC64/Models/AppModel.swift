import Foundation
import Observation

@MainActor
@Observable
final class AppModel {
    let core: CoreInfo
    /// nil without Metal. Owned here so it is created once, however often views are rebuilt.
    let renderer = DisplayRenderer()
    private(set) var dataDirectory: URL?
    private(set) var romDirectory: URL?
    private(set) var diagnostics: [String] = []

    @ObservationIgnored private let controller = EmulatorController()

    /// Prepares the data directory and loads the configuration. Problems become diagnostics: the
    /// app always opens.
    init(
        environment: [String: String] = ProcessInfo.processInfo.environment,
        applicationSupport: URL = .applicationSupportDirectory
    ) {
        core = controller.core
        do {
            let directory = try DataDirectory.prepare(
                environment: environment, applicationSupport: applicationSupport)
            let loaded = ConfigurationStore.load(from: directory.url)
            dataDirectory = directory.url
            romDirectory =
                FirmwarePaths(dataDirectory: directory.url, paths: loaded.configuration.paths)
                .romDirectory
            diagnostics = directory.diagnostics + [loaded.diagnostic].compactMap(\.self)
        } catch {
            diagnostics = ["Could not prepare the data directory: \(error.localizedDescription)"]
        }
        // The window shows these; the log is for reports from users.
        for diagnostic in diagnostics {
            Log.app.warning("\(diagnostic, privacy: .public)")
        }
    }
}
