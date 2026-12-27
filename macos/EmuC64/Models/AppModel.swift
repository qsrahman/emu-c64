import AppKit
import Foundation
import Observation

/// What to do with a file being opened.
enum OpenMode {
    /// From a menu or Finder: run a program, show a disk.
    case open
    /// Run a program, or the first one on a disk.
    case run
    /// Load without running: a program stays in memory, a disk is only mounted.
    case load
}

/// Where a program that is not BASIC can be started.
struct ProgramStart: Equatable, Sendable {
    let address: UInt16
    /// Go straight there; otherwise type SYS.
    let jumps: Bool
}

@MainActor
@Observable
final class AppModel {
    /// nil without Metal. Owned here so it is created once, however often views are rebuilt.
    let renderer: DisplayRenderer?
    let emulator: EmulatorController
    let debugger: DebuggerModel
    let input: InputController
    private(set) var inputSettings = InputSettings()
    private(set) var audioSettings = AudioSettings()
    /// Why there is no sound, if there should be.
    private(set) var audioProblem: String?
    /// Voices silenced for listening to the others; not saved.
    private(set) var mutedVoices: UInt32 = 0

    let audioBuffer: AudioBuffer
    private let audioOutput: AudioOutput
    private let playsAudio: Bool

    private(set) var dataDirectory: URL?
    private(set) var configuration = Configuration.default
    private(set) var firmware: [FirmwareReport] = []
    /// Problems found at startup.
    private(set) var diagnostics: [String] = []
    /// Mistakes in the launch arguments, shown once in an alert.
    private(set) var launchProblems: [String] = []
    /// What the launch arguments set for this run only; see `LaunchOverrides`.
    @ObservationIgnored private var launchOverrides: LaunchOverrides
    /// What the launch arguments ask to be done, once the window is up.
    @ObservationIgnored private var startup: LaunchRequest?
    /// Why the last action failed.
    private(set) var actionError: String?
    var showingSetup = false
    private(set) var settings = DisplaySettings()
    /// The last screenshot written, to report it.
    private(set) var lastScreenshot: URL?
    var showingOpenProgram = false
    var showingInsertDisk = false
    /// The D64 file in the drive; the drive's writes to it are saved there. nil without one, or
    /// for a disk that came with a save state.
    private(set) var diskURL: URL?
    /// The disks that Next and Previous Disk go through, in the order they were chosen.
    private(set) var diskList: [URL] = []
    /// The oldest disks are dropped past this, so the menu and config.json stay short.
    static let diskListLimit = 10
    @ObservationIgnored private var diskProtected = false
    /// Something to tell the user about the program just opened.
    var programNotice: String?
    /// Where the program just opened can be started, if it is not BASIC.
    var programStart: ProgramStart?
    /// The disk or archive in the Media window, for looking at; the disk in the drive is separate.
    private(set) var media: (any MediaImage)?
    private(set) var mediaURL: URL?
    /// Counts mounts, so the main window knows when to bring up the Media window.
    private(set) var mediaMounts = 0
    /// A short confirmation of a save, load or rewind, shown over the picture for a moment.
    private(set) var stateNotice: String?
    @ObservationIgnored private var noticeTask: Task<Void, Never>?
    /// The numbered slot that Save and Load to Current Slot use.
    private(set) var currentSlot = StateSlot.numbered[0]
    /// What the save slots hold, as of the last save, load or look.
    private(set) var stateEntries: [StateSlot: StateEntry] = [:]
    /// Set when going to the background paused the machine, so that coming back resumes it.
    @ObservationIgnored private var pausedInBackground = false

    /// Prepares the data directory and loads the configuration. Problems become diagnostics: the
    /// app always opens.
    init(
        environment: [String: String] = ProcessInfo.processInfo.environment,
        applicationSupport: URL = .applicationSupportDirectory,
        playsAudio: Bool = true,
        launch: LaunchRequest = LaunchRequest()
    ) {
        self.playsAudio = playsAudio
        launchOverrides = LaunchOverrides(file: .default, overrides: launch.overrides)
        let frames: FrameExchange
        let samples: AudioBuffer
        do {
            frames = try FrameExchange()
            samples = try AudioBuffer()
        } catch {
            // A few hundred kilobytes at launch: without them nothing can run.
            fatalError("could not allocate frame and audio buffers: \(error.localizedDescription)")
        }
        audioBuffer = samples
        audioOutput = AudioOutput(buffer: samples)
        emulator = EmulatorController(frames: frames, audio: samples)
        debugger = DebuggerModel(emulator: emulator)
        renderer = DisplayRenderer(frames: frames)
        input = InputController(
            send: { [emulator] state in emulator.setInput(state) },
            sendMouseMove: { [emulator] port, dx, dy in
                emulator.moveMouse(port: port, dx: dx, dy: dy)
            })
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
        if launch.problems.isEmpty {
            launchOverrides = LaunchOverrides(file: configuration, overrides: launch.overrides)
            configuration = configuration.applying(launch.overrides)
            startup = launch.hasActions ? launch : nil
        } else {
            launchProblems = launch.problems
            for problem in launch.problems {
                FileHandle.standardError.write(Data("EmuC64: \(problem)\n".utf8))
            }
        }
        restoreDisks()
        // The window shows these; the log is for reports from users.
        for diagnostic in diagnostics + launchProblems {
            Log.app.warning("\(diagnostic, privacy: .public)")
        }
        settings = DisplaySettings(configuration.video)
        applySettings()
        debugger.persist = { [weak self] saved in
            guard let self, let dataDirectory = self.dataDirectory else { return }
            try ConfigurationStore.save(debugger: saved, to: dataDirectory)
            self.configuration.debugger = saved
        }
        debugger.restore(configuration.debugger)
        inputSettings = InputSettings(configuration.input)
        input.apply(inputSettings)
        input.startControllerDiscovery()
        audioSettings = AudioSettings(configuration.audio)
        audioOutput.onRateChange = { [weak self] rate in
            self?.emulator.setSampleRate(rate)
            self?.audioProblem = self?.audioOutput.problem
        }
        applyAudio()
        emulator.setRewindSeconds(rewindSeconds)
        emulator.setSpeed(speedPercent)
        emulator.setWarpOnDriveMotor(warpsOnDriveMotor)
        refreshFirmware()
        emulator.setDriveEnabled(driveEnabled && driveROMUsable)
        showingSetup = dataDirectory != nil && !missingFirmware.isEmpty
        refreshStates()
    }

    func dismissLaunchProblems() {
        launchProblems = []
    }

    /// Does what the launch arguments asked, once. Labels come first, so that they are there when
    /// a program stops; disks go in before the program, so that it finds the drive.
    func performStartup() async {
        guard let request = startup else { return }
        startup = nil
        // Started from a script or another app's task, macOS leaves the window behind the app that
        // started it. What was asked for on the command line is wanted in front.
        NSApp.activate()
        if let labels = request.labels, !debugger.useLabels(from: labels) {
            programNotice =
                "--labels \(labels.lastPathComponent): \(debugger.message ?? "could not be read")"
        }
        if !request.disks.isEmpty {
            await insertDisks(request.disks)
        }
        if let state = request.state {
            await loadStateFile(state)
        }
        if let file = request.file {
            await openFile(file, mode: request.noRun ? .load : .open)
        }
    }

    var missingFirmware: [FirmwareReport] {
        firmware.filter { $0.role.isRequired && !$0.isUsable }
    }

    // MARK: Settings

    var machineModel: MachineModel { MachineModel(configuration.machine) }

    /// Applies at the next power on.
    func setMachineModel(_ model: MachineModel) {
        var machine = configuration.machine ?? Configuration.Machine()
        machine.videoStandard = model.isNTSC ? "NTSC" : "PAL"
        machine.sidModel = model.is8580 ? "8580" : "6581"
        let persistable = launchOverrides.persistable(machine, was: configuration.machine)
        save { try ConfigurationStore.save(machine: persistable, to: $0) }
        configuration.machine = machine
    }

    var driveEnabled: Bool { configuration.machine?.drive ?? false }

    /// Whether the 1541 ROM is there to be used.
    var driveROMUsable: Bool { firmware.first { $0.role == .drive1541 }?.isUsable ?? false }

    /// Applies at the next power on.
    func setDriveEnabled(_ enabled: Bool) {
        var machine = configuration.machine ?? Configuration.Machine()
        machine.drive = enabled
        let persistable = launchOverrides.persistable(machine, was: configuration.machine)
        configuration.machine = machine
        save { try ConfigurationStore.save(machine: persistable, to: $0) }
        emulator.setDriveEnabled(enabled && driveROMUsable)
    }

    /// Takes effect at once, and is kept even if it cannot be saved.
    func setSettings(_ new: DisplaySettings) {
        settings = new
        configuration.video = new.configuration
        save { try ConfigurationStore.save(video: new.configuration, to: $0) }
        applySettings()
    }

    func setAudioSettings(_ new: AudioSettings) {
        let persistable = launchOverrides.persistable(
            new.configuration, was: configuration.audio)
        audioSettings = new
        configuration.audio = new.configuration
        applyAudio()
        save { try ConfigurationStore.save(audio: persistable, to: $0) }
    }

    func toggleMute() {
        var settings = audioSettings
        settings.muted.toggle()
        setAudioSettings(settings)
    }

    func setVoice(_ voice: Int, muted: Bool) {
        if muted {
            mutedVoices |= 1 << voice
        } else {
            mutedVoices &= ~(1 << voice)
        }
        emulator.setVoiceMute(mutedVoices)
    }

    /// Starts or stops the device, and tells the emulator what to produce.
    private func applyAudio() {
        audioOutput.setGain(audioSettings.gain)
        let wanted = playsAudio && audioSettings.enabled
        if wanted && audioOutput.sampleRate == 0 {
            audioOutput.start()
        } else if !wanted {
            audioOutput.stop()
        }
        audioProblem = audioOutput.problem
        emulator.setSampleRate(audioOutput.sampleRate)
    }

    /// Ends playback and the emulator thread before the app goes.
    func shutdown() {
        audioOutput.stop()
        emulator.shutdown()
    }

    var pausesInBackground: Bool { configuration.general?.pauseInBackground ?? false }

    func setPausesInBackground(_ pauses: Bool) {
        var general = configuration.general ?? Configuration.General()
        general.pauseInBackground = pauses
        configuration.general = general
        save { try ConfigurationStore.save(general: general, to: $0) }
    }

    var warpsOnDriveMotor: Bool { configuration.general?.warpOnDriveMotor ?? true }

    func setWarpsOnDriveMotor(_ warps: Bool) {
        var general = configuration.general ?? Configuration.General()
        general.warpOnDriveMotor = warps
        configuration.general = general
        save { try ConfigurationStore.save(general: general, to: $0) }
        emulator.setWarpOnDriveMotor(warps)
    }

    /// The lengths of history to choose from, in seconds. 0 is off.
    static let rewindChoices = [0, 5, 10, 30]
    static let defaultRewindSeconds = 10

    var rewindSeconds: Int {
        configuration.general?.rewindSeconds ?? Self.defaultRewindSeconds
    }

    /// Takes effect at once. A shorter history drops the oldest moments; off drops all of them.
    func setRewindSeconds(_ seconds: Int) {
        var general = configuration.general ?? Configuration.General()
        general.rewindSeconds = seconds
        configuration.general = general
        save { try ConfigurationStore.save(general: general, to: $0) }
        emulator.setRewindSeconds(seconds)
    }

    static let speedChoices = [50, 100, 200]

    /// A value edited into the file that is not one of the choices counts as normal speed.
    var speedPercent: Int {
        let saved = configuration.general?.speedPercent ?? 100
        return Self.speedChoices.contains(saved) ? saved : 100
    }

    func setSpeedPercent(_ percent: Int) {
        var general = configuration.general ?? Configuration.General()
        general.speedPercent = percent
        configuration.general = general
        save { try ConfigurationStore.save(general: general, to: $0) }
        emulator.setSpeed(speedPercent)
    }

    /// Pauses as the app goes to the background, if asked to, and on return resumes only what it
    /// paused itself.
    func setAppActive(_ active: Bool) async {
        if active {
            guard pausedInBackground else { return }
            pausedInBackground = false
            await perform { try await emulator.setPaused(false) }
        } else {
            let mode = emulator.mode
            guard pausesInBackground, mode.powered, !mode.paused else { return }
            pausedInBackground = true
            await perform { try await emulator.setPaused(true) }
        }
    }

    func dismissActionError() {
        actionError = nil
    }

    func setInputSettings(_ new: InputSettings) {
        inputSettings = new
        configuration.input = new.configuration
        input.apply(new)
        save { try ConfigurationStore.save(input: new.configuration, to: $0) }
    }

    func swapJoystickPorts() {
        var settings = inputSettings
        settings.swapPorts()
        setInputSettings(settings)
    }

    /// Types text on the emulated keyboard, through the KERNAL's buffer.
    func type(_ text: String) {
        emulator.type(PETSCII.encode(text))
    }

    private func applySettings() {
        renderer?.settings = settings
        let palette = settings.palette
        Task { await perform { try await emulator.setPalette(palette) } }
    }

    private func save(_ write: (URL) throws -> Void) {
        guard let dataDirectory else { return }
        do {
            try write(dataDirectory)
            actionError = nil
        } catch {
            report(error)
        }
    }

    // MARK: Firmware

    private var firmwarePaths: FirmwarePaths? {
        dataDirectory.map { FirmwarePaths(dataDirectory: $0, paths: configuration.paths) }
    }

    var romDirectory: URL? { firmwarePaths?.romDirectory }

    func summary(of status: MachineStatus) -> String {
        guard status.powered else { return "Off" }
        let state = status.jammed ? "Halted" : status.paused ? "Paused" : "Running"
        let standard = renderer?.isNTSC == true ? "NTSC" : "PAL"
        let warp = status.warp || status.motorWarp ? ", warp" : ""
        let behind = status.catchUps > 0 ? ", fell behind \(status.catchUps) times" : ""
        return "\(state), \(standard), \(status.speed)% speed\(warp)\(behind)"
    }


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

    /// Uses dropped files in place, without copying them. Returns the names it could not place.
    @discardableResult
    func useFirmwareFiles(_ urls: [URL]) -> [String] {
        var rejected: [String] = []
        for url in urls {
            if let role = FirmwareIdentifier.role(of: url) {
                setROMFile(url, for: role)
            } else {
                rejected.append(url.lastPathComponent)
            }
        }
        return rejected
    }

    private func updatePaths(_ change: (inout Configuration.Paths) -> Void) {
        guard let dataDirectory else { return }
        var paths = configuration.paths ?? Configuration.Paths()
        change(&paths)
        do {
            try ConfigurationStore.save(
                paths: launchOverrides.persistable(paths, was: configuration.paths),
                to: dataDirectory)
            configuration.paths = paths
            actionError = nil
        } catch {
            report(error)
        }
        refreshFirmware()
    }

    // MARK: Media

    private static let recentLimit = 10

    var recentPrograms: [URL] {
        (configuration.media?.recent ?? []).map { URL(filePath: $0) }
    }

    /// A PRG or P00 is loaded into a restarted machine. A D64 or T64 is mounted, and with `.run`
    /// its first program is started. A file that is none of these, or not a good one, leaves the
    /// machine and the mounted media as they were.
    func openFile(_ url: URL, mode: OpenMode = .open) async {
        let name = url.lastPathComponent
        do {
            switch url.pathExtension.lowercased() {
            case "prg":
                // No PRG is larger than 64 KiB and its address. One byte more is enough for the
                // core to refuse it, so no more is read.
                try await open(Self.read(url, upTo: 0x10003), from: url, mode: mode)
            case let type where type.wholeMatch(of: /p[0-9][0-9]/) != nil:
                let data = try Self.read(url, upTo: 0x10003 + P00.headerSize)
                try await open(P00.program(in: data), from: url, mode: mode)
            case StateStore.fileExtension:
                await loadStateFile(url)
            case "d64":
                let disk = try Disk(Self.read(url, upTo: Disk.largestImage + 1))
                if mode == .open && driveEnabled && driveROMUsable {
                    // With a drive on, opening a disk is putting it in: the machine loads from it.
                    // It can still be browsed in the Media window.
                    media = disk
                    mediaURL = url
                    await insertDisk(url)
                } else {
                    await mount(disk, from: url, mode: mode)
                }
            case "t64":
                let archive = try TapeArchive(Self.read(url, upTo: TapeArchive.largestImage + 1))
                await mount(archive, from: url, mode: mode)
            default:
                programNotice =
                    "\(name) was not opened: only PRG, P00, D64, T64 and save state files are "
                    + "supported so far."
            }
        } catch {
            report(error, opening: name)
        }
    }

    private func open(_ program: Data, from url: URL, mode: OpenMode) async throws {
        if try await start(program, name: url.lastPathComponent, run: mode != .load) {
            rememberProgram(url)
        }
    }

    private func mount(_ image: any MediaImage, from url: URL, mode: OpenMode) async {
        media = image
        mediaURL = url
        rememberProgram(url)
        if mode == .run, let file = image.files.first(where: { $0.kind == .prg }) {
            await runMediaFile(file)
        } else {
            // Brings up the Media window.
            mediaMounts += 1
        }
    }

    /// Restarts the machine and loads the file from the mounted media, as if it were a PRG.
    func runMediaFile(_ file: MediaFile) async {
        guard let media, file.kind == .prg else {
            programNotice = "\(file.name) is not a program."
            return
        }
        do {
            _ = try await start(media.read(file), name: file.name, run: true)
        } catch {
            report(error, opening: file.name)
        }
    }

    /// Writes a program from the mounted media to a PRG file of its own.
    func saveMediaFile(_ file: MediaFile, to url: URL) {
        guard let media, file.kind == .prg else { return }
        do {
            try media.read(file).write(to: url, options: .atomic)
            programNotice = nil
        } catch {
            programNotice = "\(file.name) could not be saved: \(error.localizedDescription)"
            Log.app.error("\(error.localizedDescription, privacy: .public)")
        }
    }

    /// Reads the mounted disk again if it is the one in the drive, whose writes have just been
    /// saved to its file, so the listing shows them.
    func reloadMediaFromDrive() {
        guard let url = mediaURL, url == diskURL, url.pathExtension.lowercased() == "d64",
            let disk = try? Disk(Self.read(url, upTo: Disk.largestImage + 1))
        else { return }
        media = disk
    }

    func ejectMedia() {
        media = nil
        mediaURL = nil
    }

    /// Restarts the machine and loads a PRG image. With `run` a BASIC program is run; for anything
    /// else the user is told where it went. False if the machine could not be started.
    private func start(_ data: Data, name: String, run: Bool) async throws -> Bool {
        let program = try Program.inspect(data)
        await powerCycle()
        // Missing firmware and the like are already on screen.
        guard actionError == nil else { return false }
        try await emulator.startProgram(data, run: run)
        programStart = nil
        if program.overwritesStack {
            programNotice =
                "\(name) loads over the stack, as a program does that starts itself while a disk "
                + "drive loads it, so it may not work from here. It can be started at its load "
                + "address."
            programStart = ProgramStart(address: program.address, jumps: true)
        } else if !program.isBasic {
            programNotice = String(
                format: "%@ is loaded at $%04X (%d). It is not a BASIC program. If it starts "
                    + "where it was loaded it can be started from here; otherwise use SYS and its "
                    + "entry address.",
                name, program.address, program.address)
            programStart = ProgramStart(address: program.address, jumps: false)
        }
        return true
    }

    /// Starts the program that was just loaded: with SYS, which returns to BASIC if the program
    /// ends with RTS, or, when the stack was written over, by going there directly.
    func startLoadedProgram(_ start: ProgramStart) async {
        if start.jumps {
            await perform { try await emulator.jump(to: start.address) }
        } else {
            type("SYS \(start.address)\n")
        }
    }

    private func report(_ error: Error, opening name: String) {
        programNotice = "\(name) could not be opened: \(error.localizedDescription)"
        Log.app.error("\(error.localizedDescription, privacy: .public)")
    }

    func clearRecentPrograms() {
        saveRecent([])
    }

    private static func read(_ url: URL, upTo limit: Int) throws -> Data {
        let file = try FileHandle(forReadingFrom: url)
        defer { try? file.close() }
        return try file.read(upToCount: limit) ?? Data()
    }

    private func rememberProgram(_ url: URL) {
        let others = (configuration.media?.recent ?? []).filter { $0 != url.path }
        saveRecent(Array(([url.path] + others).prefix(Self.recentLimit)))
    }

    private func saveRecent(_ paths: [String]) {
        var media = configuration.media ?? Configuration.Media()
        media.recent = paths
        saveMedia(media)
    }

    private func saveMedia(_ media: Configuration.Media) {
        configuration.media = media
        save { try ConfigurationStore.save(media: media, to: $0) }
    }

    /// The disk list and the disk in the drive are kept, so the drive has them after a restart.
    private func saveDisks() {
        var media = configuration.media ?? Configuration.Media()
        media.disks = diskList.isEmpty ? nil : diskList.map(\.path)
        media.disk = diskURL?.path
        saveMedia(media)
    }

    /// Whatever was in the drive at the last quit goes back at the next power on, if its file is
    /// still there.
    private func restoreDisks() {
        let exists = { (path: String) in FileManager.default.fileExists(atPath: path) }
        diskList = (configuration.media?.disks ?? []).filter(exists).map { URL(filePath: $0) }
        if let path = configuration.media?.disk, exists(path) {
            diskURL = URL(filePath: path)
        }
    }

    // MARK: Machine

    /// Loads the firmware afresh and returns it. If images are missing, says which, opens the
    /// setup sheet, which shows where they go, and returns nil.
    private func usableFirmware(for action: String) -> [FirmwareImage]? {
        let images = refreshFirmware()
        let problems = firmware.filter { $0.role.isRequired && !$0.isUsable }
        guard dataDirectory != nil, problems.isEmpty else {
            if dataDirectory == nil {
                actionError = "There is no data directory to load firmware from"
            } else {
                let names = problems.map(\.role.title).formatted(.list(type: .and))
                actionError = "To \(action), add your ROM files: \(names)."
                showingSetup = true
            }
            return nil
        }
        return images
    }

    /// Loads the firmware afresh and starts the machine, or says which images are missing.
    func powerOn() async {
        guard let images = usableFirmware(for: "power on") else { return }
        renderer?.isNTSC = machineModel.isNTSC
        renderer?.showsPicture = true
        // A new machine starts running.
        pausedInBackground = false
        emulator.setDriveEnabled(driveEnabled && driveROMUsable)
        await perform {
            try await emulator.powerOn(model: machineModel, images: images)
        }
        // The disk stays in the drive when the computer is switched off.
        if actionError == nil, let diskURL, emulator.mode.drive.attached {
            await putInDrive(diskURL)
        }
    }

    /// Off and on again: memory is cleared and settings that apply at power on take effect.
    func powerCycle() async {
        await powerOff()
        await powerOn()
    }

    func powerOff() async {
        renderer?.showsPicture = false
        await perform { try await emulator.powerOff() }
    }

    func reset() async {
        await perform { try await emulator.reset() }
    }

    func togglePause() async {
        pausedInBackground = false
        await perform { try await emulator.setPaused(!emulator.status.paused) }
    }

    func toggleWarp() async {
        await perform { try await emulator.setWarp(!emulator.status.warp) }
    }

    // MARK: Disk drive

    /// The disk is read afresh from its file each time it is put in the drive.
    private func putInDrive(_ url: URL) async {
        do {
            let image = try Self.read(url, upTo: Disk.largestImage + 1)
            try await emulator.insertDisk(image, writeProtected: diskProtected, file: url)
            diskURL = url
            saveDisks()
            actionError = nil
        } catch {
            report(error, opening: url.lastPathComponent)
        }
    }

    /// A drive has to be there to take a disk. With the machine off it is switched on, and the
    /// machine started; on a machine that was started without one that is left to the user.
    private func prepareDrive() async -> Bool {
        if emulator.mode.drive.attached { return true }
        guard driveROMUsable else {
            actionError =
                "The 1541 ROM is missing or the wrong size, so there is no drive. "
                + "Choose it under Machine > Set Up Firmware."
            return false
        }
        guard !emulator.mode.powered else {
            actionError = DriveError.noDrive.errorDescription
            return false
        }
        setDriveEnabled(true)
        await powerOn()
        return emulator.mode.drive.attached
    }

    /// Puts the first of these in the drive, and makes them the disks that Next Disk goes through.
    func insertDisks(_ urls: [URL]) async {
        guard let first = urls.first else { return }
        // Those chosen together stay together, whatever their number.
        diskList = urls
        saveDisks()
        await insertDisk(first)
    }

    func insertDisk(_ url: URL) async {
        if !diskList.contains(url) {
            diskList.append(url)
            // Never the disk being put in: it is the last, and so the newest.
            diskList = Array(diskList.suffix(Self.diskListLimit))
            saveDisks()
        }
        guard await prepareDrive() else { return }
        await putInDrive(url)
        if diskURL == url {
            rememberProgram(url)
        }
    }

    /// Forgets the list, but not the disk in the drive.
    func clearDiskList() {
        diskList = diskURL.map { [$0] } ?? []
        saveDisks()
    }

    /// The next or previous of the disks chosen together, wrapping around.
    func nextDisk(offset: Int) async {
        guard diskList.count > 1 else { return }
        let index = diskURL.flatMap { diskList.firstIndex(of: $0) } ?? 0
        await insertDisk(diskList[(index + offset + diskList.count) % diskList.count])
    }

    /// Types `LOAD"*",8,1` and `RUN`, as a person would for the first program on a disk. The
    /// keys wait in the buffer while the drive loads.
    func loadFirstProgram() {
        guard emulator.mode.powered, emulator.mode.drive.hasDisk else { return }
        type("LOAD\"*\",8,1\nRUN\n")
    }

    func ejectDisk() async {
        guard emulator.mode.drive.attached else {
            diskURL = nil
            saveDisks()
            return
        }
        await perform {
            try await emulator.ejectDisk()
            diskURL = nil
            saveDisks()
        }
    }

    var diskIsWriteProtected: Bool {
        emulator.mode.drive.hasDisk ? emulator.mode.drive.writeProtected : diskProtected
    }

    func setDiskWriteProtected(_ protected: Bool) async {
        diskProtected = protected
        guard emulator.mode.drive.hasDisk else { return }
        await perform { try await emulator.setDiskWriteProtected(protected) }
    }

    /// Writes an empty, formatted disk named for its file and puts it in the drive.
    func newBlankDisk(at url: URL) async {
        do {
            let name = url.deletingPathExtension().lastPathComponent
            try BlankDisk.make(name: name).write(to: url, options: .atomic)
        } catch {
            report(error, opening: url.lastPathComponent)
            return
        }
        await insertDisk(url)
    }

    // MARK: Save states

    private var stateStore: StateStore? {
        dataDirectory.map { StateStore(directory: $0.appending(path: "states")) }
    }

    /// Moves the current slot on (or back), wrapping around the numbered slots.
    func selectSlot(offset: Int) {
        let slots = StateSlot.numbered
        let index = slots.firstIndex(of: currentSlot) ?? 0
        currentSlot = slots[(index + offset + slots.count) % slots.count]
        announce("\(currentSlot.title) selected")
    }

    private func announce(_ text: String) {
        stateNotice = text
        noticeTask?.cancel()
        noticeTask = Task {
            try? await Task.sleep(for: .seconds(2))
            if !Task.isCancelled { stateNotice = nil }
        }
    }

    /// Looks at the slots' files again.
    func refreshStates() {
        guard let stateStore else { return }
        stateEntries = Dictionary(
            uniqueKeysWithValues: StateSlot.all.compactMap { slot in
                stateStore.entry(for: slot).map { (slot, $0) }
            })
    }

    /// Keeps the running machine in the slot, with a picture of what is on the screen.
    func saveState(to slot: StateSlot = .quick) async {
        guard let stateStore, emulator.mode.powered else { return }
        var picture: Data?
        if let renderer {
            renderer.update()
            picture = Screenshot.pngData(renderer.lastFrame, border: .normal)
        }
        await perform(doing: "save \(slot.title)") {
            let state = try await emulator.saveState(thumbnail: picture)
            try stateStore.write(state, to: slot)
        }
        if actionError == nil { announce("Saved to \(slot.title)") }
        refreshStates()
    }

    /// Replaces the machine with the one in the slot, which carries its own machine model. A state
    /// that cannot be loaded leaves the running machine as it was.
    func loadState(from slot: StateSlot = .quick) async {
        guard let stateStore else { return }
        guard stateStore.entry(for: slot) != nil else {
            actionError = "\(slot.title) is empty"
            return
        }
        await load(named: slot.title) { try stateStore.read(slot) }
    }

    /// Loads a state file from anywhere, as from Finder or a drop.
    func loadStateFile(_ url: URL) async {
        await load(named: url.lastPathComponent) { try StateStore.read(url) }
    }

    private func load(named name: String, _ read: () throws -> Data) async {
        guard let images = usableFirmware(for: "load \(name)") else { return }
        await perform(doing: "load \(name)") {
            let state = try read()
            let info = try StateInfo.inspect(state)
            try await emulator.loadState(state, model: info.model, images: images)
            renderer?.isNTSC = info.model.isNTSC
            renderer?.showsPicture = true
            pausedInBackground = false
            // Whatever disk the state has is its own copy, not the file that was in the drive.
            diskURL = nil
        }
        if actionError == nil { announce("Loaded \(name)") }
        refreshStates()
    }

    /// Copies the slot's state to a file the user chose.
    func exportState(from slot: StateSlot, to url: URL) {
        guard let stateStore else { return }
        do {
            try stateStore.read(slot).write(to: url, options: .atomic)
            actionError = nil
            announce("Exported \(slot.title)")
        } catch {
            actionError = "Could not export \(slot.title): \(error.localizedDescription)"
        }
    }

    /// Puts a state file in the slot, if it is a state. Whether the chips accept it is found out
    /// when it is loaded.
    func importState(from url: URL, to slot: StateSlot) {
        guard let stateStore else { return }
        do {
            let state = try StateStore.read(url)
            _ = try StateInfo.inspect(state)
            try stateStore.write(state, to: slot)
            actionError = nil
            announce("Imported into \(slot.title)")
        } catch {
            actionError = "Could not import \(url.lastPathComponent): \(error.localizedDescription)"
        }
        refreshStates()
    }

    func deleteState(in slot: StateSlot) {
        do {
            try stateStore?.delete(slot)
            actionError = nil
        } catch {
            report(error)
        }
        refreshStates()
    }

    /// Goes back a few seconds.
    func rewind() async {
        await perform(doing: "rewind") { try await emulator.rewind() }
        if actionError == nil { announce("Rewound") }
    }

    func saveScreenshot() {
        guard let dataDirectory, let renderer else { return }
        do {
            renderer.update()
            lastScreenshot = try Screenshot.save(
                renderer.lastFrame, border: settings.border,
                to: dataDirectory.appending(path: "screenshots"))
            actionError = nil
        } catch {
            report(error)
        }
    }

    /// Puts the picture on the pasteboard, cropped like a saved screenshot.
    func copyScreenshot(to pasteboard: NSPasteboard = .general) {
        guard let renderer else { return }
        renderer.update()
        guard let png = Screenshot.pngData(renderer.lastFrame, border: settings.border) else {
            return
        }
        pasteboard.clearContents()
        pasteboard.setData(png, forType: .png)
        announce("Screenshot copied")
    }

    private func perform(_ action: () async throws -> Void) async {
        do {
            try await action()
            actionError = nil
        } catch {
            report(error)
        }
    }

    /// `perform` for something the user named: a failure says what was being done.
    private func perform(doing what: String, _ action: () async throws -> Void) async {
        do {
            try await action()
            actionError = nil
        } catch {
            actionError = "Could not \(what): \(error.localizedDescription)"
            Log.app.error("\(error.localizedDescription, privacy: .public)")
        }
    }

    private func report(_ error: Error) {
        actionError = error.localizedDescription
        Log.app.error("\(error.localizedDescription, privacy: .public)")
    }
}
