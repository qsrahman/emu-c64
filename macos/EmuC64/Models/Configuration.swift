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
        /// Connect a 1541 disk drive at power on.
        var drive: Bool?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case videoStandard = "video_standard"
            case sidModel = "sid_model"
            case drive
        }
    }

    struct Video: Codable, Equatable {
        var integerScaling: Bool?
        var smoothing: Bool?
        var crtEffect: String?
        /// 0.2 to 1: how strong the screen effect is.
        var crtStrength: Double?
        var palette: String?
        var border: String?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case integerScaling = "integer_scaling"
            case smoothing
            case crtEffect = "crt_effect"
            case crtStrength = "crt_strength"
            case palette
            case border
        }
    }

    struct KeyMapping: Codable, Equatable {
        var macKey: UInt16
        var macName: String
        var key: String

        enum CodingKeys: String, CodingKey, CaseIterable {
            case macKey = "mac_key"
            case macName = "mac_name"
            case key = "c64_key"
        }
    }

    struct Input: Codable, Equatable {
        var keyboardProfile: String?
        var port1: String?
        var port2: String?
        var deadZone: Double?
        var jumpButton: Bool?
        var autofire: Bool?
        var autofireRate: Int?
        var paddlesReversed: Bool?
        var buttonMap: [String: String]?
        var keyboardJoystick: String?
        var keyMap: [KeyMapping]?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case keyboardProfile = "keyboard_profile"
            case port1 = "joystick_port_1"
            case port2 = "joystick_port_2"
            case deadZone = "dead_zone"
            case jumpButton = "jump_button"
            case autofire
            case autofireRate = "autofire_rate"
            case paddlesReversed = "paddles_reversed"
            case buttonMap = "button_map"
            case keyboardJoystick = "keyboard_joystick"
            case keyMap = "key_map"
        }
    }

    struct Audio: Codable, Equatable {
        var enabled: Bool?
        var muted: Bool?
        var volume: Double?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case enabled, muted, volume
        }
    }

    struct General: Codable, Equatable {
        var pauseInBackground: Bool?
        /// How many seconds of play can be rewound; 0 turns rewind off.
        var rewindSeconds: Int?
        /// The pace as a percentage of the real machine's.
        var speedPercent: Int?
        var warpOnDriveMotor: Bool?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case pauseInBackground = "pause_in_background"
            case rewindSeconds = "rewind_seconds"
            case speedPercent = "speed_percent"
            case warpOnDriveMotor = "warp_on_drive_motor"
        }
    }

    struct Media: Codable, Equatable {
        /// Paths of programs opened lately, newest first.
        var recent: [String]?
        /// The disks that Next and Previous Disk go through, and the one in the drive, if any.
        var disks: [String]?
        var disk: String?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case recent, disks, disk
        }
    }

    struct Debugger: Codable, Equatable {
        var breakpoints: [UInt16]?
        var watchpoints: [Watchpoint]?
        /// Conditions of breakpoints, which are listed in `breakpoints` too.
        var conditions: [Condition]?

        struct Condition: Codable, Equatable {
            var address: UInt16
            var condition: BreakCondition
        }
        /// The label file loaded last, read again at launch.
        var labelFile: String?

        enum CodingKeys: String, CodingKey, CaseIterable {
            case breakpoints, watchpoints, conditions
            case labelFile = "label_file"
        }
    }

    var schemaVersion: Int
    var paths: Paths?
    var machine: Machine?
    var video: Video?
    var input: Input?
    var audio: Audio?
    var media: Media?
    var general: General?
    var debugger: Debugger?

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case paths
        case machine
        case video
        case input
        case audio
        case media
        case general
        case debugger
    }

    static let `default` = Configuration(
        schemaVersion: currentSchemaVersion,
        paths: Paths(
            romDirectory: "roms",
            basicROM: FirmwareRole.basic.defaultRelativePath,
            kernalROM: FirmwareRole.kernal.defaultRelativePath,
            chargenROM: FirmwareRole.chargen.defaultRelativePath,
            drive1541ROM: FirmwareRole.drive1541.defaultRelativePath),
        machine: Machine(videoStandard: "PAL", sidModel: "6581"),
        video: DisplaySettings().configuration,
        input: InputSettings().configuration,
        audio: AudioSettings().configuration)
}
