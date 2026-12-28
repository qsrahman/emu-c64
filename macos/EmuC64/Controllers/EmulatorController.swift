import Foundation
import Observation

/// The UI's handle on the emulator: typed commands go to the worker, status copies come back.
@MainActor
@Observable
final class EmulatorController {
    let core = CoreInfo.current()
    private(set) var status = MachineStatus()
    /// For menus. `status` changes ten times a second while the machine runs, and a menu rebuilt
    /// that often makes AppKit warn while it is open, so anything that builds one reads this.
    private(set) var mode = MachineMode()
    /// What the debugger asked to see, as of the last status.
    private(set) var debug: DebugSnapshot?
    private(set) var breakpoints: Set<UInt16> = []
    private(set) var conditions: [UInt16: BreakCondition] = [:]
    private(set) var eventBreaks = EventBreaks()
    private(set) var watchpoints: [Watchpoint] = []
    private(set) var busOverlay = false

    @ObservationIgnored private var worker: EmulatorWorker!

    init(frames: FrameExchange, audio: AudioBuffer) {
        // The main queue keeps the order the worker published in.
        worker = EmulatorWorker(frames: frames, audio: audio) { [weak self] status in
            DispatchQueue.main.async {
                MainActor.assumeIsolated { self?.receive(status) }
            }
        } onDebug: { [weak self] snapshot in
            DispatchQueue.main.async {
                MainActor.assumeIsolated { self?.debug = snapshot }
            }
        }
    }

    private func receive(_ new: MachineStatus) {
        status = new
        // Assigning an equal value would still be seen as a change.
        if mode != new.mode {
            mode = new.mode
        }
    }

    func powerOn(model: MachineModel, images: [FirmwareImage]) async throws {
        try await worker.send(.powerOn(model, images))
    }

    func powerOff() async throws {
        try await worker.send(.powerOff)
    }

    func reset() async throws {
        try await worker.send(.reset)
    }

    func setPaused(_ paused: Bool) async throws {
        try await worker.send(.setPaused(paused))
    }

    func setWarpOnDriveMotor(_ warps: Bool) {
        worker.post(.setWarpOnDriveMotor(warps))
    }

    func setWarp(_ warp: Bool) async throws {
        try await worker.send(.setWarp(warp))
    }

    /// The pace as a percentage of the real machine's.
    func setSpeed(_ percent: Int) {
        worker.post(.setSpeed(percent))
    }

    func setPalette(_ palette: PaletteChoice) async throws {
        try await worker.send(.setPalette(palette))
    }

    /// Applies at the next power on.
    func setDriveEnabled(_ enabled: Bool) {
        worker.post(.setDriveEnabled(enabled))
    }

    /// `file` is where the drive's writes to the disk are saved; nil keeps them in the machine.
    func insertDisk(_ image: Data, writeProtected: Bool, file: URL?) async throws {
        try await worker.send(.insertDisk(image, writeProtected: writeProtected, file: file))
    }

    func ejectDisk() async throws {
        try await worker.send(.ejectDisk)
    }

    func setDiskWriteProtected(_ protected: Bool) async throws {
        try await worker.send(.setDiskWriteProtected(protected))
    }

    func setInput(_ input: InputState) {
        worker.post(.setInput(input))
    }

    func moveMouse(port: Int, dx: Int, dy: Int) {
        worker.post(.moveMouse(port: port, dx: dx, dy: dy))
    }

    func type(_ petscii: [UInt8]) {
        worker.post(.type(petscii))
    }

    func startProgram(_ data: Data, run: Bool) async throws {
        try await worker.send(.startProgram(data, run: run))
    }

    func jump(to address: UInt16) async throws {
        try await worker.send(.jump(address))
    }

    func setSampleRate(_ rate: UInt32) {
        worker.post(.setSampleRate(rate))
    }

    /// How many seconds of history to keep for rewinding; 0 for none.
    func setRewindSeconds(_ seconds: Int) {
        worker.post(.setRewindSeconds(seconds))
    }

    func setVoiceMute(_ voices: UInt32) {
        worker.post(.setVoiceMute(voices))
    }

    /// The state of the running machine as bytes.
    func saveState(thumbnail: Data?) async throws -> Data {
        let sink = StateSink()
        try await worker.send(.saveState(thumbnail: thumbnail, sink))
        guard let data = sink.data else { throw StateError.cannotSave }
        return data
    }

    /// Replaces the machine with the saved one, started with `images`. If that fails the machine
    /// that was running keeps running.
    func loadState(_ data: Data, model: MachineModel, images: [FirmwareImage]) async throws {
        try await worker.send(.loadState(data, model, images))
    }

    /// Goes back a few seconds.
    func rewind() async throws {
        try await worker.send(.rewind)
    }

    /// A condition for an address that is not a breakpoint is dropped.
    func setBreakpoints(_ addresses: Set<UInt16>, conditions when: [UInt16: BreakCondition] = [:]) {
        breakpoints = addresses
        conditions = when.filter { addresses.contains($0.key) }
        worker.post(.setBreakpoints(addresses, conditions))
    }

    func setEventBreaks(_ events: EventBreaks) {
        eventBreaks = events
        worker.post(.setEventBreaks(events))
    }

    func setRegisters(_ registers: Registers) async throws {
        try await worker.send(.setRegisters(registers))
    }

    func setWatchpoints(_ new: [Watchpoint]) {
        watchpoints = new
        worker.post(.setWatchpoints(new))
    }

    /// The recorded bus cycles as text, a line each.
    func readTrace() async throws -> Data {
        let sink = StateSink()
        try await worker.send(.readTrace(sink))
        return sink.data ?? Data()
    }

    /// Runs until the CPU arrives at the address, or a breakpoint.
    func run(to address: UInt16) async throws {
        try await worker.send(.runTo(address))
    }

    func watch(_ request: DebugRequest?) async throws {
        try await worker.send(.watch(request))
        if request == nil {
            debug = nil
        }
    }

    func setBusOverlay(_ shown: Bool) {
        busOverlay = shown
        worker.post(.setBusOverlay(shown))
    }

    func step(_ kind: StepKind) async throws {
        try await worker.send(.step(kind))
    }

    func writeMemory(_ value: UInt8, at address: UInt16, ramView: Bool) async throws {
        try await worker.send(.writeMemory(value, at: address, ramView: ramView))
    }

    /// All 64 KiB of a view.
    func readMemory(ramView: Bool) async throws -> Data {
        let sink = StateSink()
        try await worker.send(.readMemory(ramView: ramView, sink))
        return sink.data ?? Data()
    }

    /// The instructions of a listing, made by the worker.
    func disassemble(_ listing: DebugRequest.Listing) async throws -> [DebugSnapshot.Instruction] {
        let sink = ListingSink()
        try await worker.send(.disassemble(listing, sink))
        return sink.instructions
    }

    func shutdown() {
        worker.shutdown()
    }
}
