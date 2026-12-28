import C64Core
import Foundation

struct CoreError: LocalizedError, Equatable {
    let code: UInt32
    let errorDescription: String?

    init(_ error: C64Error) {
        code = error.code.rawValue
        errorDescription = withUnsafeBytes(of: error.message) { bytes in
            String(decoding: bytes.prefix(while: { $0 != 0 }), as: UTF8.self)
        }
    }
}

struct MachineModel: Equatable, Sendable {
    var isNTSC = false
    var is8580 = false

    init(isNTSC: Bool = false, is8580: Bool = false) {
        self.isNTSC = isNTSC
        self.is8580 = is8580
    }

    /// Unknown or missing values mean PAL and 6581.
    init(_ configuration: Configuration.Machine?) {
        isNTSC = configuration?.videoStandard == "NTSC"
        is8580 = configuration?.sidModel == "8580"
    }
}

/// What a PRG image would load.
struct Program: Equatable, Sendable {
    let address: UInt16
    let length: Int
    /// Loads where BASIC programs live, so RUN starts it.
    let isBasic: Bool

    /// Writes on the CPU's stack, $0100 to $01FF, which BASIC is using while the program loads.
    var overwritesStack: Bool { address < 0x0200 && Int(address) + length > 0x0100 }

    /// Validates `data` without loading it.
    static func inspect(_ data: Data) throws -> Program {
        var program = C64Program()
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_prg_inspect($0.baseAddress, $0.count, &program, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return Program(
            address: program.address, length: Int(program.length), isBasic: program.basic)
    }
}

enum StateError: LocalizedError {
    case cannotSave, nothingToRewind

    var errorDescription: String? {
        switch self {
        case .cannotSave: "The machine is off, so there is no state to save"
        case .nothingToRewind: "There is nothing to rewind to yet"
        }
    }
}

/// What a saved state says about itself.
struct StateInfo: Equatable, Sendable {
    let model: MachineModel
    /// Emulated time since power on, in cycles.
    let cycles: UInt64
    /// A PNG, if the state was saved with a picture.
    let thumbnail: Data?

    /// Checks the container of `data` (not the chips inside it, which only a load checks) and
    /// describes it. Safe on any thread.
    static func inspect(_ data: Data) throws -> StateInfo {
        var info = C64StateInfo()
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_state_inspect($0.baseAddress, $0.count, &info, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        let thumbnail = info.thumbnail.map { Data(bytes: $0, count: info.thumbnail_length) }
        return StateInfo(
            model: MachineModel(
                isNTSC: info.model.video_standard == C64_VIDEO_NTSC,
                is8580: info.model.sid_model == C64_SID_8580),
            cycles: info.cycles, thumbnail: thumbnail)
    }
}

/// Owns one C machine. Not Sendable: the emulator worker is its only user.
final class Machine {
    let handle: OpaquePointer
    /// Held so that it outlives the C machine that writes into it.
    private let frames: FrameExchange
    private var audio: AudioBuffer?
    /// A long listing, kept while the same one is asked for: it is made once per navigation, not
    /// with every status (see `Debugger.swift`).
    var keptListing: (request: DebugRequest.Listing, lines: [DebugSnapshot.Instruction])?

    init(model: MachineModel, frames: FrameExchange) throws {
        self.frames = frames
        var configuration = C64MachineModel(
            video_standard: model.isNTSC ? C64_VIDEO_NTSC : C64_VIDEO_PAL,
            sid_model: model.is8580 ? C64_SID_8580 : C64_SID_6581)
        var created: OpaquePointer?
        var error = C64Error()
        guard c64_machine_create(&configuration, &created, &error) == C64_RESULT_OK,
            let created
        else { throw CoreError(error) }
        handle = created
        c64_machine_set_frame_exchange(handle, frames.handle)
    }

    deinit {
        c64_machine_destroy(handle)
    }

    /// The core copies the bytes before returning.
    func load(_ image: FirmwareImage) throws {
        let role: C64FirmwareRole
        switch image.role {
        case .basic: role = C64_FIRMWARE_BASIC
        case .kernal: role = C64_FIRMWARE_KERNAL
        case .chargen: role = C64_FIRMWARE_CHARGEN
        case .drive1541: role = C64_FIRMWARE_DRIVE1541
        }
        precondition(image.sha256.count == Int(C64_SHA256_SIZE))
        var error = C64Error()
        let result = image.bytes.withUnsafeBytes { bytes in
            image.sha256.withUnsafeBytes { digest in
                c64_machine_load_firmware(
                    handle, role, bytes.baseAddress, bytes.count,
                    digest.bindMemory(to: UInt8.self).baseAddress, &error)
            }
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
    }

    func powerOn() throws {
        var error = C64Error()
        guard c64_machine_power_on(handle, &error) == C64_RESULT_OK else { throw CoreError(error) }
    }

    /// Holds the buffer so that it outlives the C machine that writes into it. nil stops output.
    func setAudio(_ buffer: AudioBuffer?, sampleRate: UInt32) {
        audio = buffer
        c64_machine_set_audio(handle, buffer?.handle, buffer == nil ? 0 : sampleRate)
    }

    func setVoiceMute(_ voices: UInt32) {
        c64_machine_set_voice_mute(handle, voices)
    }

    func setPalette(_ palette: PaletteChoice) {
        c64_machine_set_palette(
            handle, palette == .colodore ? C64_PALETTE_COLODORE : C64_PALETTE_PEPTO)
    }

    func apply(_ input: InputState) {
        setKeys(input.keys)
        setJoysticks(input.port1, input.port2)
    }

    /// Exactly these keys are down.
    func setKeys(_ keys: Set<C64KeyID>) {
        for key in C64KeyID.all {
            c64_machine_set_key(handle, C64Key(key.code), keys.contains(key))
        }
    }

    func setJoysticks(_ port1: JoystickSwitches, _ port2: JoystickSwitches) {
        c64_machine_set_joystick(handle, 1, port1.rawValue)
        c64_machine_set_joystick(handle, 2, port2.rawValue)
    }

    /// What the SID reads from the port's paddle lines, 0 to 255 each; 255 is nothing attached.
    func setPaddles(port: Int, _ values: PaddleValues) {
        c64_machine_set_paddles(handle, UInt32(port), values.x, values.y)
    }

    /// A 1351 mouse moved right and down by these many counts.
    func moveMouse(port: Int, dx: Int, dy: Int) {
        c64_machine_move_mouse(handle, UInt32(port), Int32(clamping: dx), Int32(clamping: dy))
    }

    /// Returns how many bytes the keyboard buffer took.
    func type(_ petscii: [UInt8]) -> Int {
        petscii.withUnsafeBufferPointer {
            c64_machine_type_text(handle, $0.baseAddress, $0.count)
        }
    }

    /// The CPU fetches its next instruction from `address`.
    func jump(to address: UInt16) throws {
        var error = C64Error()
        guard c64_machine_jump(handle, address, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
    }

    func reset() {
        c64_machine_reset(handle)
    }

    func run(cycles: UInt64) throws {
        var error = C64Error()
        guard c64_machine_run_cycles(handle, cycles, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
    }

    var isBasicReady: Bool { c64_machine_basic_ready(handle) }

    /// The core copies the program into RAM before returning.
    func loadProgram(_ data: Data) throws -> Program {
        var program = C64Program()
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_machine_load_prg(handle, $0.baseAddress, $0.count, &program, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return Program(
            address: program.address, length: Int(program.length), isBasic: program.basic)
    }

    /// The whole machine as bytes, with an optional PNG to describe it. Does not change the machine.
    func saveState(thumbnail: Data? = nil) throws -> Data {
        var thumbnail = thumbnail ?? Data()
        var size = c64_machine_state_size(handle, thumbnail.count)
        if size == 0 && !thumbnail.isEmpty {
            // Too large a picture: the state matters more.
            thumbnail = Data()
            size = c64_machine_state_size(handle, 0)
        }
        guard size > 0 else { throw StateError.cannotSave }
        var state = Data(count: size)
        var written = 0
        var error = C64Error()
        let result = thumbnail.withUnsafeBytes { picture in
            state.withUnsafeMutableBytes { out in
                c64_machine_save_state(
                    handle, picture.baseAddress, picture.count, out.baseAddress, out.count,
                    &written, &error)
            }
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return state.prefix(written)
    }

    /// Replaces the machine with a saved one, which must be for this model and these ROMs. If it
    /// cannot be loaded the machine is exactly as it was.
    func loadState(_ data: Data) throws {
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_machine_load_state(handle, $0.baseAddress, $0.count, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
    }

    var snapshot: C64MachineSnapshot {
        var snapshot = C64MachineSnapshot()
        c64_machine_get_snapshot(handle, &snapshot)
        return snapshot
    }
}
