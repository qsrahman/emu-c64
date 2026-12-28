import Foundation

/// The part of the status that changes only when the user or the machine does something.
struct MachineMode: Equatable, Sendable {
    var powered = false
    var paused = false
    var warp = false
    var drive = DriveMode()
}

/// A copy of the machine's state for the UI.
struct MachineStatus: Equatable, Sendable {
    var powered = false
    var paused = false
    /// Running as fast as the host allows.
    var warp = false
    /// Doing so only while the drive's motor runs. Not in `mode`: it comes and goes with the disk.
    var motorWarp = false
    /// The CPU ran a JAM opcode; only reset recovers.
    var jammed = false
    var cycles: UInt64 = 0
    var pc: UInt16 = 0
    /// Emulated time as a percentage of real time, over the last interval.
    var speed = 0
    /// Times the worker fell so far behind that it dropped time.
    var catchUps = 0
    /// Paused because a breakpoint was reached or a step over finished.
    var stoppedByDebugger = false
    /// The access that stopped it, if a watchpoint did.
    var watchHit: WatchHit?
    var drive = DriveStatus()
    /// Why the disk could not be written back to its file, until another disk goes in.
    var diskError: String?

    var mode: MachineMode {
        MachineMode(powered: powered, paused: paused, warp: warp, drive: drive.mode)
    }
}

/// Where the worker leaves the instructions it listed, for whoever asked.
final class ListingSink: @unchecked Sendable {
    private let lock = NSLock()
    private var stored: [DebugSnapshot.Instruction] = []

    var instructions: [DebugSnapshot.Instruction] {
        get { lock.withLock { stored } }
        set { lock.withLock { stored = newValue } }
    }
}

/// Where the worker leaves the bytes of a state it saved, for whoever asked.
final class StateSink: @unchecked Sendable {
    private let lock = NSLock()
    private var stored: Data?

    var data: Data? {
        get { lock.withLock { stored } }
        set { lock.withLock { stored = newValue } }
    }
}

enum MachineCommand: Sendable {
    case powerOn(MachineModel, [FirmwareImage])
    case powerOff
    case reset
    case setPaused(Bool)
    case setWarp(Bool)
    /// Warps while the drive's motor runs.
    case setWarpOnDriveMotor(Bool)
    /// The pace as a percentage of the real machine's, above zero. Warp overrides it.
    case setSpeed(Int)
    case setPalette(PaletteChoice)
    /// Whether the next power on connects a 1541, which needs its ROM among the images.
    case setDriveEnabled(Bool)
    /// Puts a D64 in the drive. Whatever the drive writes to it goes back to `file`, if there is
    /// one, once the disk has stopped.
    case insertDisk(Data, writeProtected: Bool, file: URL?)
    case ejectDisk
    case setDiskWriteProtected(Bool)
    case setInput(InputState)
    /// PETSCII to type, a keyboard buffer at a time.
    case type([UInt8])
    /// A PRG image to load once BASIC is up, and with `run`, to run if it is a BASIC program.
    case startProgram(Data, run: Bool)
    /// Makes the CPU carry on from this address.
    case jump(UInt16)
    /// The audio device's sample rate; 0 when nothing is playing.
    case setSampleRate(UInt32)
    case setVoiceMute(UInt32)
    /// Puts the state, with a picture if given, in the sink.
    case saveState(thumbnail: Data?, StateSink)
    /// Loads into a new machine of this model, so a state that cannot be loaded leaves the
    /// running one alone.
    case loadState(Data, MachineModel, [FirmwareImage])
    /// Goes back a few seconds, to one of the states kept while running.
    case rewind
    /// How many seconds of history to keep; 0 stops keeping any.
    case setRewindSeconds(Int)
    /// A 1351 on this port moved right and down by these many counts.
    case moveMouse(port: Int, dx: Int, dy: Int)
    case setBreakpoints(Set<UInt16>, [UInt16: BreakCondition])
    case setEventBreaks(EventBreaks)
    case setRegisters(Registers)
    case setWatchpoints([Watchpoint])
    /// Puts the recorded bus cycles in the sink, a line each.
    case readTrace(StateSink)
    /// What to copy out for the debugger with each status; nil when nobody is looking.
    case watch(DebugRequest?)
    case setBusOverlay(Bool)
    case step(StepKind)
    case runTo(UInt16)
    case writeMemory(UInt8, at: UInt16, ramView: Bool)
    /// Puts all 64 KiB of a view in the sink.
    case readMemory(ramView: Bool, StateSink)
    /// Puts the instructions of a listing in the sink.
    case disassemble(DebugRequest.Listing, ListingSink)
}

enum ProgramError: LocalizedError {
    case machineOff, basicNotReady

    var errorDescription: String? {
        switch self {
        case .machineOff: "The machine is off"
        case .basicNotReady: "BASIC did not start, so the program was not loaded"
        }
    }
}

/// The thread that owns the machine. Everything that touches it happens there; other threads only
/// queue commands and receive status copies.
///
/// `@unchecked Sendable`: `queue` and `stopping` are guarded by `condition`, and every other
/// mutable property belongs to the worker thread alone.
final class EmulatorWorker: @unchecked Sendable {
    private struct Request {
        let command: MachineCommand
        /// nil for input, which nothing waits for.
        let completion: CheckedContinuation<Void, Error>?
    }

    private static let tick: TimeInterval = 0.004
    /// Cycles run between looks at the command queue when warping.
    private static let warpChunk: UInt64 = 20_000
    /// How long BASIC gets to start before a program load gives up: about ten seconds of C64 time.
    private static let bootLimit: UInt64 = 10_000_000
    private static let statusInterval = Duration.milliseconds(100)
    /// States kept for rewinding: one a second of emulated time. The number is set by the user.
    private static let defaultHistoryLimit = 10
    /// How far back one rewind goes, in emulated seconds.
    private static let rewindSeconds: UInt64 = 2

    private let condition = NSCondition()
    private let finished = DispatchSemaphore(value: 0)
    private let onStatus: @Sendable (MachineStatus) -> Void
    private let onDebug: @Sendable (DebugSnapshot?) -> Void
    private let frames: FrameExchange
    private let audio: AudioBuffer
    private var queue: [Request] = []
    private var stopping = false

    // Worker thread only.
    private var machine: Machine?
    private var paused = false
    private var warp = false
    private var warpsOnDriveMotor = false
    private var motorWarp = false
    /// Warping, whether asked for or because of the drive.
    private var unpaced: Bool { warp || motorWarp }
    private var speed = 100
    private var palette = PaletteChoice.pepto
    private var driveEnabled = false
    /// Where the disk in the drive is written back to; nil for a disk that has no file.
    private var diskFile: URL?
    private var diskError: String?
    private var input = InputState()
    private var autofire = [Autofire(), Autofire()]
    private var keys = KeyPacer()
    private var joysticks = JoystickPacer()
    /// What the joystick lines show now: `input`'s, a little later if they changed fast.
    private var joysticksHeld = [JoystickSwitches(), JoystickSwitches()]
    private var sampleRate: UInt32 = 0
    private var voiceMute: UInt32 = 0
    private var typing: ArraySlice<UInt8> = []
    private var pacing = PacingAccumulator()
    private var lastTick = ContinuousClock.now
    private var lastStatus = ContinuousClock.now
    private var cyclesAtLastStatus: UInt64 = 0
    private var catchUps = 0
    private var history: [(cycles: UInt64, state: Data)] = []
    private var historyLimit = EmulatorWorker.defaultHistoryLimit
    private var breakpoints: Set<UInt16> = []
    private var conditions: [UInt16: BreakCondition] = [:]
    private var eventBreaks = EventBreaks()
    private var watchpoints: [Watchpoint] = []
    private var watchHit: WatchHit?
    private var watched: DebugRequest?
    private var busOverlay = false
    private var stoppedByDebugger = false

    init(
        frames: FrameExchange, audio: AudioBuffer,
        onStatus: @escaping @Sendable (MachineStatus) -> Void,
        onDebug: @escaping @Sendable (DebugSnapshot?) -> Void
    ) {
        self.onDebug = onDebug
        self.frames = frames
        self.audio = audio
        self.onStatus = onStatus
        let thread = Thread { [self] in run() }
        thread.name = "emulator"
        thread.qualityOfService = .userInteractive
        thread.start()
    }

    /// Queues a command and returns once the worker has applied it. The status has been published
    /// by then.
    func send(_ command: MachineCommand) async throws {
        try await withCheckedThrowingContinuation {
            (completion: CheckedContinuation<Void, Error>) in
            enqueue(Request(command: command, completion: completion))
        }
    }

    /// Queues a command without waiting for it. Order with `send` is kept.
    func post(_ command: MachineCommand) {
        enqueue(Request(command: command, completion: nil))
    }

    private func enqueue(_ request: Request) {
        condition.lock()
        defer { condition.unlock() }
        guard !stopping else {
            request.completion?.resume(throwing: CancellationError())
            return
        }
        queue.append(request)
        condition.signal()
    }

    /// Stops the thread and destroys the machine. Blocks until done; safe to call twice.
    func shutdown() {
        condition.lock()
        stopping = true
        condition.signal()
        condition.unlock()
        finished.wait()
        finished.signal()
    }

    private func run() {
        while true {
            condition.lock()
            if queue.isEmpty && !stopping {
                if machine == nil || paused {
                    condition.wait()
                } else if !unpaced {
                    condition.wait(until: Date(timeIntervalSinceNow: Self.tick))
                }
            }
            let requests = queue
            queue = []
            let stop = stopping
            condition.unlock()

            for request in requests {
                do {
                    try apply(request.command)
                    if let completion = request.completion {
                        publish()
                        completion.resume()
                    }
                } catch {
                    publish()
                    request.completion?.resume(throwing: error)
                }
            }
            if stop { break }
            advance()
        }
        flushDisk()
        machine = nil
        finished.signal()
    }

    private func apply(_ command: MachineCommand) throws {
        switch command {
        case .powerOn(let model, let images):
            let new = try makeMachine(model, images, withDrive: driveEnabled)
            try new.powerOn()
            flushDisk()
            diskFile = nil  // the new machine has no disk; the app puts it back
            diskError = nil
            install(new)
        case .loadState(let data, let model, let images):
            let new = try makeMachine(model, images, withDrive: false)
            try new.loadState(data)
            flushDisk()
            diskFile = nil  // a state's disk is its own copy, not the file the old one came from
            diskError = nil
            install(new)
        case .saveState(let thumbnail, let sink):
            guard let machine else { throw StateError.cannotSave }
            sink.data = try machine.saveState(thumbnail: thumbnail)
        case .rewind:
            try rewind()
        case .setRewindSeconds(let seconds):
            historyLimit = max(0, seconds)
            if history.count > historyLimit {
                history.removeFirst(history.count - historyLimit)
            }
        case .powerOff:
            typing = []
            history = []
            flushDisk()
            machine = nil
            motorWarp = false
            diskFile = nil
            audio.restart(cushion: 0)
            paused = false
            cyclesAtLastStatus = 0
        case .reset:
            typing = []
            machine?.reset()
            restartSound()
        case .setBreakpoints(let value, let when):
            breakpoints = value
            conditions = when
            machine?.setBreakpoints(value, conditions: when)
        case .setEventBreaks(let value):
            eventBreaks = value
            machine?.setEventBreaks(value)
        case .setRegisters(let value):
            guard let machine else { throw ProgramError.machineOff }
            try machine.setRegisters(value)
        case .setWatchpoints(let value):
            watchpoints = value
            machine?.setWatchpoints(value)
        case .readTrace(let sink):
            guard let machine else { throw ProgramError.machineOff }
            let lines = machine.traceLines(DebugRequest.recordedCycles)
            sink.data = Data(lines.map { $0 + "\n" }.joined().utf8)
        case .watch(let value):
            watched = value
            applyCapture()
        case .setBusOverlay(let value):
            busOverlay = value
            applyCapture()
        case .step(let kind):
            try step(kind)
        case .runTo(let address):
            guard let machine else { throw ProgramError.machineOff }
            stoppedByDebugger = false
            watchHit = nil
            machine.run(to: address)
            paused = false
            restartSound()
            restartClock()
        case .writeMemory(let value, let address, let ramView):
            machine?.write(value, at: address, ramView: ramView)
        case .readMemory(let ramView, let sink):
            guard let machine else { throw ProgramError.machineOff }
            sink.data = Data(machine.read(at: 0, count: 0x10000, ramView: ramView))
        case .disassemble(let listing, let sink):
            guard let machine else { throw ProgramError.machineOff }
            sink.instructions = machine.disassemble(listing)
        case .setPaused(let value):
            machine?.cancelStepOver()
            stoppedByDebugger = false
            watchHit = nil
            paused = value && machine != nil
            restartSound()
            restartClock()
        case .setWarp(let value):
            warp = value
            restartSound()
            restartClock()
        case .setWarpOnDriveMotor(let value):
            warpsOnDriveMotor = value
            followDriveMotor()
        case .setSpeed(let value):
            speed = max(1, value)
            restartSound()
            restartClock()
        case .setSampleRate(let value):
            sampleRate = value
            restartSound()
        case .setVoiceMute(let value):
            voiceMute = value
            machine?.setVoiceMute(value)
        case .moveMouse(let port, let dx, let dy):
            machine?.moveMouse(port: port, dx: dx, dy: dy)
        case .setInput(let value):
            let before = input
            input = value
            applyPaddles(before: before)
            // Keys and joysticks are paced, so a quick tap is seen.
            keys.push(value.keys)
            joysticks.push([value.port1, value.port2])
        case .startProgram(let data, let run):
            try start(data, run: run)
        case .jump(let address):
            guard let machine else { throw ProgramError.machineOff }
            try machine.jump(to: address)
        case .type(let bytes):
            if machine != nil {
                typing.append(contentsOf: bytes)
            }
        case .setPalette(let value):
            palette = value
            machine?.setPalette(value)
        case .setDriveEnabled(let value):
            driveEnabled = value
        case .insertDisk(let image, let writeProtected, let file):
            guard let machine, machine.driveStatus.attached else { throw DriveError.noDrive }
            flushDisk()
            try machine.insertDisk(image, writeProtected: writeProtected)
            diskFile = file
            diskError = nil
        case .ejectDisk:
            guard let machine, machine.driveStatus.attached else { throw DriveError.noDrive }
            flushDisk()
            machine.ejectDisk()
            diskFile = nil
            diskError = nil
        case .setDiskWriteProtected(let value):
            guard let machine, machine.driveStatus.attached else { throw DriveError.noDrive }
            machine.setDiskWriteProtected(value)
        }
    }

    private func makeMachine(
        _ model: MachineModel, _ images: [FirmwareImage], withDrive: Bool
    ) throws -> Machine {
        let new = try Machine(model: model, frames: frames)
        new.setPalette(palette)
        new.setVoiceMute(voiceMute)
        for image in images {
            try new.load(image)
        }
        if withDrive {
            try new.attachDrive()
        }
        return new
    }

    /// Writes what the drive has written to the disk back to the disk's file, atomically. A disk
    /// whose file cannot be written keeps its changes in the machine, and is let go of: trying
    /// again on every status would not help, and the user is told.
    private func flushDisk() {
        guard let machine, let url = diskFile else { return }
        let status = machine.driveStatus
        guard status.hasDisk, status.modified, !status.writeProtected else { return }
        do {
            try machine.diskImage().write(to: url, options: .atomic)
            machine.commitDisk()
        } catch {
            diskError = "Could not save \(url.lastPathComponent): \(error.localizedDescription)"
            diskFile = nil
        }
    }

    /// Once the motor has stopped DOS is done with the disk, so what was written is safe to save.
    private func flushDiskWhenIdle() {
        guard let machine, diskFile != nil else { return }
        let status = machine.driveStatus
        if status.modified && !status.motor {
            flushDisk()
        }
    }

    /// Makes a machine that is on the one in use, and starts it running.
    private func install(_ new: Machine) {
        keys.restart()
        joysticks.restart()
        typing = []
        history = []
        machine = new
        machine?.setBreakpoints(breakpoints, conditions: conditions)
        machine?.setEventBreaks(eventBreaks)
        machine?.setWatchpoints(watchpoints)
        applyCapture()
        stoppedByDebugger = false
        watchHit = nil
        // What is held now is held on the new machine.
        autofire = [Autofire(), Autofire()]
        applyJoysticks()
        applyPaddles(before: InputState())
        paused = false
        catchUps = 0
        warp = false
        motorWarp = false
        cyclesAtLastStatus = 0
        restartSound()
        restartClock()
    }

    private func applyCapture() {
        machine?.setCapture(trace: watched?.trace == true, overlay: busOverlay)
    }

    private func step(_ kind: StepKind) throws {
        guard let machine else { throw ProgramError.machineOff }
        machine.cancelStepOver()
        stoppedByDebugger = false
        watchHit = nil
        paused = true
        switch kind {
        case .cycle: try machine.run(cycles: 1)
        case .instruction: try machine.step()
        case .frame:
            if let stop = try machine.runFrame() {
                note(stop)
            }
        case .out:
            if machine.beginStepOut() {
                paused = false
            }
        case .over:
            // A subroutine runs at the usual pace until it returns.
            if machine.beginStepOver() {
                paused = false
            } else {
                try machine.step()
            }
        }
        restartSound()
        restartClock()
    }

    private func note(_ stop: DebugStop) {
        stoppedByDebugger = true
        if case .watch(let hit) = stop {
            watchHit = hit
        }
    }

    /// Keeps a state about every second of emulated time, if the machine is running at its own
    /// pace: warp would fill the history with moments nobody saw.
    private func recordHistory(_ machine: Machine) {
        guard historyLimit > 0 else { return }
        let snapshot = machine.snapshot
        if let last = history.last, snapshot.cycles - last.cycles < UInt64(snapshot.clock_hz) {
            return
        }
        guard let state = try? machine.saveState() else { return }
        history.append((snapshot.cycles, state))
        if history.count > historyLimit {
            history.removeFirst()
        }
    }

    private func rewind() throws {
        guard let machine else { throw ProgramError.machineOff }
        let snapshot = machine.snapshot
        let step = Self.rewindSeconds * UInt64(snapshot.clock_hz)
        let wanted = history.lastIndex { $0.cycles + step <= snapshot.cycles }
        // Not back to a moment that is hardly past: that would only look like a hiccup.
        guard let index = wanted ?? history.indices.first,
            history[index].cycles + UInt64(snapshot.clock_hz) / 2 <= snapshot.cycles
        else { throw StateError.nothingToRewind }
        try machine.loadState(history[index].state)
        history.removeSubrange((index + 1)...)
        typing = []
        keys.restart()
        joysticks.restart()
        restartSound()
        restartClock()
    }

    /// Runs the machine unpaced and unheard up to BASIC's prompt, so the program starts at once.
    private func start(_ data: Data, run: Bool) throws {
        guard let machine else { throw ProgramError.machineOff }
        machine.setAudio(nil, sampleRate: 0)
        defer {
            restartSound()
            restartClock()
        }
        var cycles: UInt64 = 0
        while !machine.isBasicReady {
            guard cycles < Self.bootLimit else { throw ProgramError.basicNotReady }
            try machine.run(cycles: Self.warpChunk)
            cycles += Self.warpChunk
        }
        if try machine.loadProgram(data).isBasic && run {
            typing = ArraySlice(PETSCII.encode("RUN\n"))
        }
    }

    /// Paddles are state: when a port stops having them, the machine is told there are none.
    private func applyPaddles(before: InputState) {
        guard let machine else { return }
        for (port, old, new) in [
            (1, before.paddles1, input.paddles1), (2, before.paddles2, input.paddles2),
        ] where old != new {
            machine.setPaddles(port: port, new ?? .none)
        }
    }

    private func applyJoysticks() {
        guard let machine else { return }
        let snapshot = machine.snapshot
        let ports = joysticksHeld.enumerated().map { index, held in
            autofire[index].apply(
                to: held, shotsPerSecond: input.autofireRate, cycles: snapshot.cycles,
                clockHz: snapshot.clock_hz)
        }
        machine.setJoysticks(ports[0], ports[1])
    }

    /// Drops samples that are now stale and connects the SID, unless there is nothing to hear:
    /// no device, paused, or running faster than real time.
    private func restartSound() {
        guard let machine else { return }
        let audible = sampleRate > 0 && !paused && !unpaced
        machine.setAudio(
            audible ? audio : nil,
            sampleRate: AudioPacing.emulatedRate(sampleRate, speed: speed))
        audio.restart(cushion: audible ? AudioPacing.targetFill(sampleRate: sampleRate) : 0)
    }

    private func restartClock() {
        pacing = PacingAccumulator()
        lastTick = .now
        lastStatus = .now
    }

    private func advance() {
        guard let machine, !paused else { return }
        let now = ContinuousClock.now
        var cycles = Self.warpChunk
        if !unpaced {
            let clockHz = UInt64(machine.snapshot.clock_hz) * UInt64(speed) / 100
            let paced = pacing.cycles(for: now - lastTick, clockHz: UInt32(clockHz))
            cycles = paced.cycles
            if paced.capped {
                catchUps += 1
            }
        }
        lastTick = now
        if sampleRate > 0 && !unpaced {
            machine.setAudio(
                audio,
                sampleRate: AudioPacing.emulatedRate(
                    AudioPacing.correctedRate(sampleRate: sampleRate, fill: audio.available),
                    speed: speed))
        }
        if !keys.isIdle, let next = keys.next(at: machine.snapshot.cycles) {
            machine.setKeys(next)
        }
        if !joysticks.isIdle, let next = joysticks.next(at: machine.snapshot.cycles) {
            joysticksHeld = next
        }
        applyJoysticks()
        if !typing.isEmpty {
            typing.removeFirst(machine.type(Array(typing.prefix(10))))
        }
        if cycles > 0 {
            // Cannot fail: the machine is powered for as long as it exists.
            let stop = (try? machine.runDebug(cycles: cycles)) ?? nil
            if !unpaced {
                recordHistory(machine)
            }
            if let stop {
                paused = true
                note(stop)
                restartSound()
                restartClock()
                publish()
                return
            }
            followDriveMotor()
        }
        if now - lastStatus >= Self.statusInterval {
            publish()
        }
    }

    /// Starts or ends the drive's warp as its motor goes on or off.
    private func followDriveMotor() {
        let wanted = warpsOnDriveMotor && machine?.driveStatus.motor == true
        guard wanted != motorWarp else { return }
        motorWarp = wanted
        restartSound()
        // The pace starts afresh; the status interval, which the speed is measured over, goes on.
        pacing = PacingAccumulator()
        lastTick = .now
    }

    private func publish() {
        var status = MachineStatus()
        status.warp = warp
        status.motorWarp = motorWarp
        flushDiskWhenIdle()
        status.diskError = diskError
        if let machine {
            status.drive = machine.driveStatus
            let snapshot = machine.snapshot
            let now = ContinuousClock.now
            let interval = (now - lastStatus) / .seconds(1)
            if !paused && interval > 0.01 {
                let emulated =
                    Double(snapshot.cycles - cyclesAtLastStatus) / Double(snapshot.clock_hz)
                status.speed = Int((emulated / interval * 100).rounded())
            }
            lastStatus = now
            cyclesAtLastStatus = snapshot.cycles
            status.powered = true
            status.paused = paused
            status.jammed = snapshot.jammed
            status.cycles = snapshot.cycles
            status.pc = snapshot.pc
            status.catchUps = catchUps
            status.stoppedByDebugger = stoppedByDebugger
            status.watchHit = watchHit
        }
        onStatus(status)
        if let watched {
            onDebug(machine?.debugSnapshot(watched))
        }
    }
}
