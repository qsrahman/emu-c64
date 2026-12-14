import Foundation

/// Where each firmware image is expected. Nothing here touches the filesystem, and nothing
/// resolves against the working directory or the app bundle.
struct FirmwarePaths {
    let romDirectory: URL
    private let paths: Configuration.Paths

    init(dataDirectory: URL, paths: Configuration.Paths?) {
        self.paths = paths ?? Configuration.Paths()
        romDirectory = Self.resolve(
            self.paths.romDirectory, default: "roms", against: dataDirectory,
            directoryHint: .isDirectory)
    }

    func url(for role: FirmwareRole) -> URL {
        let override =
            switch role {
            case .basic: paths.basicROM
            case .kernal: paths.kernalROM
            case .chargen: paths.chargenROM
            case .drive1541: paths.drive1541ROM
            }
        return Self.resolve(
            override, default: role.defaultRelativePath, against: romDirectory,
            directoryHint: .notDirectory)
    }

    /// An empty or missing value means the default; a relative one is under `base`.
    private static func resolve(
        _ value: String?, default fallback: String, against base: URL,
        directoryHint: URL.DirectoryHint
    ) -> URL {
        let path = value.flatMap { $0.isEmpty ? nil : $0 } ?? fallback
        return path.hasPrefix("/")
            ? URL(filePath: path, directoryHint: directoryHint)
            : base.appending(path: path, directoryHint: directoryHint)
    }
}
