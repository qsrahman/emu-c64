import Foundation

/// What the command line asks for. See `docs/launch-arguments.md`.
struct LaunchRequest: Equatable {
    /// Settings for this run only, laid over `config.json` and never written to it.
    var overrides = Configuration(schemaVersion: Configuration.currentSchemaVersion)
    /// Opened as File > Open does.
    var file: URL?
    /// With `file`: load a program without running it, and only mount a disk.
    var noRun = false
    var disks: [URL] = []
    var state: URL?
    /// Names for addresses in the debugger, for this run only.
    var labels: URL?
    var showHelp = false
    var showVersion = false
    /// Mistakes in the arguments. With any, nothing else in the request is used.
    var problems: [String] = []

    /// Whether anything is to be done once the machine can be used.
    var hasActions: Bool { file != nil || !disks.isEmpty || state != nil || labels != nil }

    var isEmpty: Bool { self == LaunchRequest() }
}

enum LaunchArguments {
    private struct Problem: Error {
        let message: String
    }

    private struct Option: Sendable {
        let name: String
        /// How the value is shown in the help; nil for an option without one.
        let value: String?
        let help: String
        /// Options of one group exclude each other.
        var group: String?
        var repeatable = false
        let apply: @Sendable (inout LaunchRequest, String, URL) throws -> Void

        var groupName: String { group ?? name }
    }

    private static func path(_ value: String, in directory: URL) -> String {
        URL(filePath: value, relativeTo: directory).standardizedFileURL.path
    }

    private static func setMachine(
        _ change: @escaping @Sendable (inout Configuration.Machine) -> Void
    ) -> @Sendable (inout LaunchRequest, String, URL) -> Void {
        { request, _, _ in
            var machine = request.overrides.machine ?? Configuration.Machine()
            change(&machine)
            request.overrides.machine = machine
        }
    }

    private static func setPath(
        _ change: @escaping @Sendable (inout Configuration.Paths, String) -> Void
    ) -> @Sendable (inout LaunchRequest, String, URL) -> Void {
        { request, value, directory in
            var paths = request.overrides.paths ?? Configuration.Paths()
            change(&paths, path(value, in: directory))
            request.overrides.paths = paths
        }
    }

    private static let options: [Option] = [
        Option(
            name: "--pal", value: nil, help: "PAL machine", group: "video",
            apply: setMachine { $0.videoStandard = "PAL" }),
        Option(
            name: "--ntsc", value: nil, help: "NTSC machine", group: "video",
            apply: setMachine { $0.videoStandard = "NTSC" }),
        Option(
            name: "--sid-model", value: "6581|8580", help: "SID model",
            apply: { request, value, _ in
                guard ["6581", "8580"].contains(value) else {
                    throw Problem(message: "--sid-model: \"\(value)\" is not 6581 or 8580.")
                }
                var machine = request.overrides.machine ?? Configuration.Machine()
                machine.sidModel = value
                request.overrides.machine = machine
            }),
        Option(
            name: "--drive", value: nil, help: "connect the 1541 disk drive", group: "drive",
            apply: setMachine { $0.drive = true }),
        Option(
            name: "--no-drive", value: nil, help: "no disk drive", group: "drive",
            apply: setMachine { $0.drive = false }),
        Option(
            name: "--mute", value: nil, help: "start with the sound muted",
            apply: { request, _, _ in
                var audio = request.overrides.audio ?? Configuration.Audio()
                audio.muted = true
                request.overrides.audio = audio
            }),
        Option(
            name: "--rom-dir", value: "DIR", help: "the folder of the ROM images",
            apply: setPath { $0.romDirectory = $1 }),
        Option(
            name: "--basic", value: "FILE", help: "the BASIC ROM",
            apply: setPath { $0.basicROM = $1 }),
        Option(
            name: "--kernal", value: "FILE", help: "the KERNAL ROM",
            apply: setPath { $0.kernalROM = $1 }),
        Option(
            name: "--chargen", value: "FILE", help: "the character ROM",
            apply: setPath { $0.chargenROM = $1 }),
        Option(
            name: "--drive-rom", value: "FILE", help: "the 1541 ROM",
            apply: setPath { $0.drive1541ROM = $1 }),
        Option(
            name: "--disk", value: "FILE", help: "put a D64 in the drive; may be repeated",
            repeatable: true,
            apply: { request, value, directory in
                request.disks.append(URL(filePath: path(value, in: directory)))
            }),
        Option(
            name: "--state", value: "FILE", help: "load a save state",
            apply: { request, value, directory in
                request.state = URL(filePath: path(value, in: directory))
            }),
        Option(
            name: "--labels", value: "FILE",
            help: "debugger labels (VICE or name = $addr lines); not remembered",
            apply: { request, value, directory in
                request.labels = URL(filePath: path(value, in: directory))
            }),
        Option(
            name: "--no-run", value: nil, help: "with a file: load a program without running it",
            apply: { request, _, _ in request.noRun = true }),
        Option(
            name: "--help", value: nil, help: "show this text and exit",
            apply: { request, _, _ in request.showHelp = true }),
        Option(
            name: "--version", value: nil, help: "show the version and exit",
            apply: { request, _, _ in request.showVersion = true }),
    ]

    static var helpText: String {
        let usage = "Usage: EmuC64 [options] [FILE]\n\n"
            + "FILE is a PRG, P00, D64, T64 or save state, opened as File > Open does.\n"
            + "Options apply to this run only; config.json is not changed.\n\n"
        let width = options.map { ($0.name + ($0.value.map { " " + $0 } ?? "")).count }.max() ?? 0
        let lines = options.map { option in
            let left = option.name + (option.value.map { " " + $0 } ?? "")
            return "  " + left.padding(toLength: width, withPad: " ", startingAt: 0) + "  "
                + option.help
        }
        return usage + lines.joined(separator: "\n") + "\n"
    }

    /// Arguments that macOS and Xcode add themselves, with the value that follows the first two
    /// kinds, are not ours.
    private static func removingSystemArguments(_ arguments: [String]) -> [String] {
        var result: [String] = []
        var index = 0
        while index < arguments.count {
            let argument = arguments[index]
            if argument.hasPrefix("-NS") || argument.hasPrefix("-Apple") {
                index += 2
            } else if argument.hasPrefix("-psn_") {
                index += 1
            } else {
                result.append(argument)
                index += 1
            }
        }
        return result
    }

    /// `arguments` are those after the program name. Relative paths are taken from
    /// `workingDirectory`.
    static func parse(_ arguments: [String], workingDirectory: URL) -> LaunchRequest {
        var request = LaunchRequest()
        var problems: [String] = []
        var given: [String: String] = [:]
        var positional: [String] = []
        let arguments = removingSystemArguments(arguments)

        var index = 0
        while index < arguments.count {
            let argument = arguments[index]
            index += 1
            if argument == "--" {
                positional += arguments[index...]
                break
            }
            guard argument.hasPrefix("-"), argument != "-" else {
                positional.append(argument)
                continue
            }
            let name: String
            var value: String?
            if let equals = argument.firstIndex(of: "="), argument.hasPrefix("--") {
                name = String(argument[..<equals])
                value = String(argument[argument.index(after: equals)...])
            } else {
                name = argument
            }
            guard let option = options.first(where: { $0.name == name }) else {
                problems.append("Unknown option \(name).")
                continue
            }
            if option.value == nil {
                if value != nil {
                    problems.append("\(name) takes no value.")
                    continue
                }
            } else if value == nil, index < arguments.count {
                // Whatever follows, as the value, so that a file may be called "--odd".
                value = arguments[index]
                index += 1
            }
            if option.value != nil, value?.isEmpty != false {
                problems.append("\(name) needs a value.")
                continue
            }
            if let earlier = given[option.groupName], !option.repeatable {
                problems.append(
                    earlier == name
                        ? "\(name) was given twice." : "\(name) conflicts with \(earlier).")
                continue
            }
            given[option.groupName] = name
            do {
                try option.apply(&request, value ?? "", workingDirectory)
            } catch let problem as Problem {
                problems.append(problem.message)
            } catch {
                problems.append("\(name): \(error.localizedDescription)")
            }
        }

        if let first = positional.first {
            request.file = URL(filePath: path(first, in: workingDirectory))
            for extra in positional.dropFirst() {
                problems.append("Unexpected argument \(extra): only one file can be opened.")
            }
        }
        if request.noRun, request.file == nil {
            problems.append("--no-run needs a file to open.")
        }
        if request.state != nil, request.file != nil || !request.disks.isEmpty {
            problems.append("--state cannot be combined with a file or --disk.")
        }
        if !request.disks.isEmpty, request.overrides.machine?.drive == false {
            problems.append("--disk needs the drive, but --no-drive was given.")
        }

        if request.showHelp || request.showVersion {
            // Asking what the options are is not a mistake in them.
            problems = []
        }
        request.problems = problems
        return request
    }

    /// The request of this run. `--help` and `--version` are answered here, before any window.
    static func fromProcess() -> LaunchRequest {
        // The test host is started with arguments of the test runner's.
        guard ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil else {
            return LaunchRequest()
        }
        let request = parse(
            Array(CommandLine.arguments.dropFirst()),
            workingDirectory: URL(
                filePath: FileManager.default.currentDirectoryPath, directoryHint: .isDirectory))
        if request.showHelp {
            print(helpText, terminator: "")
            exit(0)
        }
        if request.showVersion {
            let version =
                Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String
            print("Emu C64 \(version ?? "unknown")")
            exit(0)
        }
        return request
    }
}

extension Configuration {
    /// `self` with the fields that `overrides` sets replaced.
    func applying(_ overrides: Configuration) -> Configuration {
        var result = self
        if let new = overrides.machine {
            var machine = result.machine ?? Machine()
            machine.videoStandard = new.videoStandard ?? machine.videoStandard
            machine.sidModel = new.sidModel ?? machine.sidModel
            machine.drive = new.drive ?? machine.drive
            result.machine = machine
        }
        if let new = overrides.paths {
            var paths = result.paths ?? Paths()
            paths.romDirectory = new.romDirectory ?? paths.romDirectory
            paths.basicROM = new.basicROM ?? paths.basicROM
            paths.kernalROM = new.kernalROM ?? paths.kernalROM
            paths.chargenROM = new.chargenROM ?? paths.chargenROM
            paths.drive1541ROM = new.drive1541ROM ?? paths.drive1541ROM
            result.paths = paths
        }
        if let new = overrides.audio {
            var audio = result.audio ?? Audio()
            audio.muted = new.muted ?? audio.muted
            result.audio = audio
        }
        return result
    }
}

/// Keeps what a run was told on the command line out of `config.json`. A section is saved whole,
/// so a value that was overridden is put back to the file's own, unless the user changed it from
/// what the run was using: from then on it is theirs.
struct LaunchOverrides {
    private let file: Configuration
    private var machine: Configuration.Machine?
    private var paths: Configuration.Paths?
    private var audio: Configuration.Audio?

    init(file: Configuration, overrides: Configuration) {
        self.file = file
        machine = overrides.machine
        paths = overrides.paths
        audio = overrides.audio
    }

    private static func keep<V: Equatable>(
        _ new: inout V?, was: V?, _ override: inout V?, file: V?
    ) {
        guard override != nil else { return }
        if new == was {
            new = file
        } else {
            override = nil
        }
    }

    /// `was` is what the run had before the change that gives `value`.
    mutating func persistable(
        _ value: Configuration.Machine, was: Configuration.Machine?
    ) -> Configuration.Machine {
        guard machine != nil else { return value }
        var value = value
        Self.keep(
            &value.videoStandard, was: was?.videoStandard, &machine!.videoStandard,
            file: file.machine?.videoStandard)
        Self.keep(
            &value.sidModel, was: was?.sidModel, &machine!.sidModel, file: file.machine?.sidModel)
        Self.keep(&value.drive, was: was?.drive, &machine!.drive, file: file.machine?.drive)
        return value
    }

    mutating func persistable(
        _ value: Configuration.Paths, was: Configuration.Paths?
    ) -> Configuration.Paths {
        guard paths != nil else { return value }
        var value = value
        Self.keep(
            &value.romDirectory, was: was?.romDirectory, &paths!.romDirectory,
            file: file.paths?.romDirectory)
        Self.keep(
            &value.basicROM, was: was?.basicROM, &paths!.basicROM, file: file.paths?.basicROM)
        Self.keep(
            &value.kernalROM, was: was?.kernalROM, &paths!.kernalROM, file: file.paths?.kernalROM)
        Self.keep(
            &value.chargenROM, was: was?.chargenROM, &paths!.chargenROM,
            file: file.paths?.chargenROM)
        Self.keep(
            &value.drive1541ROM, was: was?.drive1541ROM, &paths!.drive1541ROM,
            file: file.paths?.drive1541ROM)
        return value
    }

    mutating func persistable(
        _ value: Configuration.Audio, was: Configuration.Audio?
    ) -> Configuration.Audio {
        guard audio != nil else { return value }
        var value = value
        Self.keep(&value.muted, was: was?.muted, &audio!.muted, file: file.audio?.muted)
        return value
    }
}
