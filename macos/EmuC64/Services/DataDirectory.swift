import Foundation

/// The per-user data directory: `Application Support/emu-c64`, or `EMU_C64_HOME`.
struct DataDirectory: Equatable {
    static let folderName = "emu-c64"
    static let overrideVariable = "EMU_C64_HOME"
    static let subdirectories = [
        "roms/c64", "roms/drive1541", "media", "states", "screenshots", "logs",
    ]

    let url: URL
    let usingOverride: Bool
    /// Problems the user should know about, such as a rejected override.
    let diagnostics: [String]

    /// Chooses the data directory and creates its layout, falling back to the default when the
    /// override is unusable. Throws only if the default cannot be prepared either.
    static func prepare(
        environment: [String: String],
        applicationSupport: URL,
        fileManager: FileManager = .default
    ) throws -> DataDirectory {
        var diagnostics: [String] = []

        if let override = environment[overrideVariable] {
            if override.hasPrefix("/") {
                let url = URL(fileURLWithPath: override, isDirectory: true)
                do {
                    try createLayout(at: url, fileManager: fileManager)
                    try checkWritable(url, fileManager: fileManager)
                    return DataDirectory(url: url, usingOverride: true, diagnostics: [])
                } catch {
                    diagnostics.append(
                        "\(overrideVariable) ignored: \(override) is unusable "
                            + "(\(error.localizedDescription))")
                }
            } else {
                diagnostics.append(
                    "\(overrideVariable) ignored: it must be a non-empty absolute path, "
                        + "not \"\(override)\"")
            }
        }

        let url = applicationSupport.appending(path: folderName, directoryHint: .isDirectory)
        try createLayout(at: url, fileManager: fileManager)
        return DataDirectory(url: url, usingOverride: false, diagnostics: diagnostics)
    }

    private static func createLayout(at root: URL, fileManager: FileManager) throws {
        for subdirectory in subdirectories {
            try fileManager.createDirectory(
                at: root.appending(path: subdirectory, directoryHint: .isDirectory),
                withIntermediateDirectories: true)
        }
        let note = root.appending(path: "roms/README.txt")
        if !fileManager.fileExists(atPath: note.path) {
            // Only a hint. Users may make roms/ read-only to protect their firmware.
            try? Data(romNote.utf8).write(to: note, options: .atomic)
        }
    }

    /// Existing folders satisfy `createLayout` even when nothing can be written to them. The app
    /// writes to the root and these folders, never to roms/.
    private static func checkWritable(_ root: URL, fileManager: FileManager) throws {
        let written = subdirectories.filter { !$0.hasPrefix("roms/") }
        for path in [root.path] + written.map({ root.appending(path: $0).path })
        where !fileManager.isWritableFile(atPath: path) {
            throw CocoaError(.fileWriteNoPermission, userInfo: [NSFilePathErrorKey: path])
        }
    }

    static let romNote = """
        Put your own Commodore firmware images here. Emu C64 does not include or download any.
        Use only ROMs you are legally entitled to use.

          c64/basic.rom        BASIC, 8 KiB
          c64/kernal.rom       KERNAL, 8 KiB
          c64/chargen.rom      character generator, 4 KiB
          drive1541/1541.rom   1541 drive firmware (only for full drive emulation)

        """
}
