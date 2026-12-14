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
                diagnostic: tildeDiagnostic(configuration.paths))
        } catch {
            return Loaded(
                configuration: .default,
                diagnostic: "config.json could not be used (\(error.localizedDescription)); "
                    + "using defaults")
        }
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
