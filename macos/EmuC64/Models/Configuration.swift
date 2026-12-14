import Foundation

/// `config.json`. Keys not listed here are ignored; the app never rewrites an existing file.
struct Configuration: Codable, Equatable {
    static let currentSchemaVersion = 1

    struct Paths: Codable, Equatable {
        var romDirectory: String?
        var basicROM: String?
        var kernalROM: String?
        var chargenROM: String?
        var drive1541ROM: String?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case romDirectory = "rom_directory"
            case basicROM = "basic_rom"
            case kernalROM = "kernal_rom"
            case chargenROM = "chargen_rom"
            case drive1541ROM = "drive1541_rom"
        }
    }

    struct Machine: Codable, Equatable {
        var videoStandard: String?
        var sidModel: String?

        enum CodingKeys: String, CodingKey {
            case videoStandard = "video_standard"
            case sidModel = "sid_model"
        }
    }

    var schemaVersion: Int
    var paths: Paths?
    var machine: Machine?

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case paths
        case machine
    }

    static let `default` = Configuration(
        schemaVersion: currentSchemaVersion,
        paths: Paths(
            romDirectory: "roms",
            basicROM: FirmwareRole.basic.defaultRelativePath,
            kernalROM: FirmwareRole.kernal.defaultRelativePath,
            chargenROM: FirmwareRole.chargen.defaultRelativePath,
            drive1541ROM: FirmwareRole.drive1541.defaultRelativePath),
        machine: Machine(videoStandard: "PAL", sidModel: "6581"))
}
