import Foundation

enum ConfigurationStore {
    struct Loaded: Equatable {
        let configuration: Configuration
        let diagnostic: String?
    }

    private struct Version: Decodable {
        let schema_version: Int
    }

    /// Reads `config.json`, writing the default only if there is none. A file that cannot be used
    /// is reported and left untouched, and the defaults apply.
    static func load(from dataDirectory: URL, fileManager: FileManager = .default) -> Loaded {
        let url = dataDirectory.appending(path: "config.json")
        do {
            // attributesOfItem does not follow a symlink, so a link whose target is missing
            // still counts as present and is never replaced.
            guard (try? fileManager.attributesOfItem(atPath: url.path)) != nil else {
                let encoder = JSONEncoder()
                encoder.outputFormatting = [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes]
                try encoder.encode(Configuration.default).write(to: url, options: .atomic)
                return Loaded(configuration: .default, diagnostic: nil)
            }
            let data = try Data(contentsOf: url)
            let decoder = JSONDecoder()
            // Check the version first: a newer file may not decode as this schema at all.
            let version = try decoder.decode(Version.self, from: data).schema_version
            guard version == Configuration.currentSchemaVersion else {
                return Loaded(
                    configuration: .default,
                    diagnostic: "config.json: unsupported schema_version \(version); "
                        + "using defaults")
            }
            let configuration = try decoder.decode(Configuration.self, from: data)
            return Loaded(
                configuration: configuration,
                diagnostic: tildeDiagnostic(configuration.paths)
                    ?? machineDiagnostic(configuration.machine))
        } catch {
            return Loaded(
                configuration: .default,
                diagnostic: "config.json could not be used (\(error.localizedDescription)); "
                    + "using defaults")
        }
    }

    struct SaveError: LocalizedError {
        let errorDescription: String?
    }

    static func save(paths: Configuration.Paths, to dataDirectory: URL) throws {
        try save(
            paths, as: "paths", keys: Configuration.Paths.CodingKeys.allCases.map(\.rawValue),
            to: dataDirectory)
    }

    static func save(machine: Configuration.Machine, to dataDirectory: URL) throws {
        try save(
            machine, as: "machine", keys: Configuration.Machine.CodingKeys.allCases.map(\.rawValue),
            to: dataDirectory)
    }

    static func save(video: Configuration.Video, to dataDirectory: URL) throws {
        try save(
            video, as: "video", keys: Configuration.Video.CodingKeys.allCases.map(\.rawValue),
            to: dataDirectory)
    }

    static func save(input: Configuration.Input, to dataDirectory: URL) throws {
        try save(
            input, as: "input", keys: Configuration.Input.CodingKeys.allCases.map(\.rawValue),
            to: dataDirectory)
    }

    static func save(audio: Configuration.Audio, to dataDirectory: URL) throws {
        try save(
            audio, as: "audio", keys: Configuration.Audio.CodingKeys.allCases.map(\.rawValue),
            to: dataDirectory)
    }

    static func save(media: Configuration.Media, to dataDirectory: URL) throws {
        try save(
            media, as: "media", keys: Configuration.Media.CodingKeys.allCases.map(\.rawValue),
            to: dataDirectory)
    }

    static func save(general: Configuration.General, to dataDirectory: URL) throws {
        try save(
            general, as: "general",
            keys: Configuration.General.CodingKeys.allCases.map(\.rawValue), to: dataDirectory)
    }

    static func save(debugger: Configuration.Debugger, to dataDirectory: URL) throws {
        try save(
            debugger, as: "debugger",
            keys: Configuration.Debugger.CodingKeys.allCases.map(\.rawValue), to: dataDirectory)
    }

    /// Replaces one object of `config.json`, keeping every other key, including ones inside it that
    /// this app does not know. Refuses to write over a file it cannot use, so that nothing the user
    /// wrote is lost.
    private static func save(
        _ value: some Encodable, as section: String, keys: [String], to dataDirectory: URL,
        fileManager: FileManager = .default
    ) throws {
        var url = dataDirectory.appending(path: "config.json")
        var object: [String: Any] = ["schema_version": Configuration.currentSchemaVersion]
        if (try? fileManager.attributesOfItem(atPath: url.path)) != nil {
            // Write through a symlink rather than replacing it.
            url = url.resolvingSymlinksInPath()
            guard let data = try? Data(contentsOf: url),
                let existing = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
                existing["schema_version"] as? Int == Configuration.currentSchemaVersion
            else {
                throw SaveError(
                    errorDescription: "config.json cannot be read, so it was not changed. "
                        + "Fix or remove it first.")
            }
            object = existing
        }
        let encoded = try JSONEncoder().encode(value)
        var merged = object[section] as? [String: Any] ?? [:]
        for key in keys {
            merged[key] = nil
        }
        let new = try JSONSerialization.jsonObject(with: encoded) as? [String: Any] ?? [:]
        object[section] = merged.merging(new) { _, replacement in replacement }
        try JSONSerialization.data(
            withJSONObject: object, options: [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes]
        ).write(to: url, options: .atomic)
    }

    private static func machineDiagnostic(_ machine: Configuration.Machine?) -> String? {
        if let video = machine?.videoStandard, !["PAL", "NTSC"].contains(video) {
            return "config.json: unknown video_standard \"\(video)\"; using PAL"
        }
        if let sid = machine?.sidModel, !["6581", "8580"].contains(sid) {
            return "config.json: unknown sid_model \"\(sid)\"; using 6581"
        }
        return nil
    }

    /// Paths are used as written. A leading `~` would silently name a folder called "~".
    private static func tildeDiagnostic(_ paths: Configuration.Paths?) -> String? {
        guard let paths else { return nil }
        let values: [(Configuration.Paths.CodingKeys, String?)] = [
            (.romDirectory, paths.romDirectory), (.basicROM, paths.basicROM),
            (.kernalROM, paths.kernalROM), (.chargenROM, paths.chargenROM),
            (.drive1541ROM, paths.drive1541ROM),
        ]
        let keys = values.filter { $0.1?.hasPrefix("~") == true }.map(\.0.rawValue)
        return keys.isEmpty
            ? nil
            : "config.json: \"~\" is not expanded in \(keys.joined(separator: ", ")); "
                + "use an absolute path"
    }
}
