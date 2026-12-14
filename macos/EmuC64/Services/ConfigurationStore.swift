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
            guard fileManager.fileExists(atPath: url.path) else {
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
            return Loaded(
                configuration: try decoder.decode(Configuration.self, from: data),
                diagnostic: nil)
        } catch {
            return Loaded(
                configuration: .default,
                diagnostic: "config.json could not be used (\(error.localizedDescription)); "
                    + "using defaults")
        }
    }
}
