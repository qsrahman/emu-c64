import C64Core

/// The C sample ring: the emulator thread writes the SID's output and the audio callback reads it.
///
/// `@unchecked Sendable`: the C object is built for one producer and one consumer on different
/// threads, and every call here is one or the other's.
final class AudioBuffer: @unchecked Sendable {
    /// About a third of a second at 48 kHz.
    static let capacity = 1 << 14

    let handle: OpaquePointer

    init() throws {
        var created: OpaquePointer?
        var error = C64Error()
        guard c64_audio_create(Self.capacity, &created, &error) == C64_RESULT_OK, let created else {
            throw CoreError(error)
        }
        handle = created
    }

    deinit {
        c64_audio_destroy(handle)
    }

    /// Consumer side. Safe on the audio thread.
    @discardableResult
    func read(into destination: UnsafeMutablePointer<Int16>, count: Int) -> Int {
        c64_audio_read(handle, destination, count)
    }

    /// Producer side: drops what is waiting and leaves `cushion` samples of silence.
    func restart(cushion: Int) {
        c64_audio_flush(handle)
        c64_audio_write_silence(handle, cushion)
    }

    var available: Int { c64_audio_available(handle) }
    var stats: C64AudioStats { c64_audio_stats(handle) }
}
