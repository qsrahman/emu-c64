import Foundation

/// The part of the status that changes only when the user or the machine does something.
struct MachineMode: Equatable, Sendable {
    var powered = false
    var paused = false
    var warp = false
}

/// A copy of the machine's state for the UI.
struct MachineStatus: Equatable, Sendable {
    var powered = false
    var paused = false
    /// Running as fast as the host allows.
    var warp = false
    /// The CPU ran a JAM opcode; only reset recovers.
    var jammed = false
    var cycles: UInt64 = 0
    var pc: UInt16 = 0
    /// Emulated time as a percentage of real time, over the last interval.
    var speed = 0
    /// Times the worker fell so far behind that it dropped time.
    var catchUps = 0

    var mode: MachineMode {
        MachineMode(powered: powered, paused: paused, warp: warp)
    }
}

enum MachineCommand: Sendable {
    case powerOn(MachineModel, [FirmwareImage])
    case powerOff
    case reset
    case setPaused(Bool)
    case setWarp(Bool)
    case setPalette(PaletteChoice)
    case setInput(InputState)
    /// PETSCII to type, a keyboard buffer at a time.
    case type([UInt8])
    /// A PRG image to load once BASIC is up, and with `run`, to run if it is a BASIC program.
    case startProgram(Data, run: Bool)
    /// The audio device's sample rate; 0 when nothing is playing.
    case setSampleRate(UInt32)
    case setVoiceMute(UInt32)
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

    private let condition = NSCondition()
    private let finished = DispatchSemaphore(value: 0)
    private let onStatus: @Sendable (MachineStatus) -> Void
    private let frames: FrameExchange
    private let audio: AudioBuffer
    private var queue: [Request] = []
    private var stopping = false

    // Worker thread only.
    private var machine: Machine?
    private var paused = false
    private var warp = false
    private var palette = PaletteChoice.pepto
    private var input = InputState()
    private var autofire = [Autofire(), Autofire()]
    private var keys = KeyPacer()
    private var sampleRate: UInt32 = 0
    private var voiceMute: UInt32 = 0
    private var typing: ArraySlice<UInt8> = []
    private var pacing = PacingAccumulator()
    private var lastTick = ContinuousClock.now
    private var lastStatus = ContinuousClock.now
    private var cyclesAtLastStatus: UInt64 = 0
    private var catchUps = 0

    init(
        frames: FrameExchange, audio: AudioBuffer,
        onStatus: @escaping @Sendable (MachineStatus) -> Void
    ) {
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
                } else if !warp {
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
        machine = nil
        finished.signal()
    }

    private func apply(_ command: MachineCommand) throws {
        switch command {
        case .powerOn(let model, let images):
            let new = try Machine(model: model, frames: frames)
            new.setPalette(palette)
            new.setVoiceMute(voiceMute)
            for image in images {
                try new.load(image)
            }
            try new.powerOn()
            keys.restart()
            typing = []
            machine = new
            // What is held now is held on the new machine.
            autofire = [Autofire(), Autofire()]
            applyJoysticks()
            paused = false
            catchUps = 0
            warp = false
            cyclesAtLastStatus = 0
            restartSound()
            restartClock()
        case .powerOff:
            typing = []
            machine = nil
            audio.restart(cushion: 0)
            paused = false
            cyclesAtLastStatus = 0
        case .reset:
            typing = []
            machine?.reset()
            restartSound()
        case .setPaused(let value):
            paused = value && machine != nil
            restartSound()
            restartClock()
        case .setWarp(let value):
            warp = value
            restartSound()
            restartClock()
        case .setSampleRate(let value):
            sampleRate = value
            restartSound()
        case .setVoiceMute(let value):
            voiceMute = value
            machine?.setVoiceMute(value)
        case .setInput(let value):
            input = value
            // Joysticks act at once; keys are paced.
            applyJoysticks()
            keys.push(value.keys)
        case .startProgram(let data, let run):
            try start(data, run: run)
        case .type(let bytes):
            if machine != nil {
                typing.append(contentsOf: bytes)
            }
        case .setPalette(let value):
            palette = value
            machine?.setPalette(value)
        }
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

    private func applyJoysticks() {
        guard let machine else { return }
        let snapshot = machine.snapshot
        let ports = [input.port1, input.port2].enumerated().map { index, held in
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
        let audible = sampleRate > 0 && !paused && !warp
        machine.setAudio(audible ? audio : nil, sampleRate: sampleRate)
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
        if !warp {
            let paced = pacing.cycles(for: now - lastTick, clockHz: machine.snapshot.clock_hz)
            cycles = paced.cycles
            if paced.capped {
                catchUps += 1
            }
        }
        lastTick = now
        if sampleRate > 0 && !warp {
            machine.setAudio(
                audio,
                sampleRate: AudioPacing.correctedRate(sampleRate: sampleRate, fill: audio.available))
        }
        if !keys.isIdle, let next = keys.next(at: machine.snapshot.cycles) {
            machine.setKeys(next)
        }
        applyJoysticks()
        if !typing.isEmpty {
            typing.removeFirst(machine.type(Array(typing.prefix(10))))
        }
        if cycles > 0 {
            // Cannot fail: the machine is powered for as long as it exists.
            try? machine.run(cycles: cycles)
        }
        if now - lastStatus >= Self.statusInterval {
            publish()
        }
    }

    private func publish() {
        var status = MachineStatus()
        status.warp = warp
        if let machine {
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
        }
        onStatus(status)
    }
}
