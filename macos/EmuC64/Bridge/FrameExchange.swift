import C64Core

/// The C frame exchange: the emulator thread publishes into it and the renderer takes from it.
///
/// `@unchecked Sendable`: the C object is built for one producer and one consumer on different
/// threads. The machine is the producer; only the main actor consumes.
final class FrameExchange: @unchecked Sendable {
    let handle: OpaquePointer

    init() throws {
        var created: OpaquePointer?
        var error = C64Error()
        guard c64_frames_create(&created, &error) == C64_RESULT_OK, let created else {
            throw CoreError(error)
        }
        handle = created
    }

    deinit {
        c64_frames_destroy(handle)
    }

    /// Calls `body` with the newest frame. Its pixels are valid only inside `body`.
    @MainActor
    func withLatestFrame(_ body: (C64VideoFrame) -> Void) {
        var frame = C64VideoFrame()
        guard c64_frames_acquire(handle, &frame) else { return }
        defer { c64_frames_release(handle) }
        body(frame)
    }
}
