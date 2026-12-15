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

    @ObservationIgnored private var worker: EmulatorWorker!

    init(frames: FrameExchange, audio: AudioBuffer) {
        worker = EmulatorWorker(frames: frames, audio: audio) { [weak self] status in
            // The main queue keeps the order the worker published in.
            DispatchQueue.main.async {
                MainActor.assumeIsolated { self?.receive(status) }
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

    func setWarp(_ warp: Bool) async throws {
        try await worker.send(.setWarp(warp))
    }

    func setPalette(_ palette: PaletteChoice) async throws {
        try await worker.send(.setPalette(palette))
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

    func shutdown() {
        worker.shutdown()
    }
}
