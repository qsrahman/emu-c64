/// Spaces out changes to the held keys in emulated time, so that the KERNAL, which scans the
/// keyboard sixty times a second, sees every one. Without this a quick press and release would both
/// land between two scans, and typing fast would lose letters.
struct KeyPacer {
    /// Cycles each state is held: a little over the KERNAL's scan interval of about 16,400.
    static let holdCycles: UInt64 = 20_000
    /// About 500 characters typed faster than they can be delivered, far beyond any typist. Past it
    /// only the newest state is kept, so that a runaway source cannot grow the queue for ever.
    private static let limit = 1024

    private var waiting: [Set<C64KeyID>] = []
    private var latest: Set<C64KeyID> = []
    private var changedAt: UInt64?

    var isIdle: Bool { waiting.isEmpty }

    mutating func push(_ keys: Set<C64KeyID>) {
        guard keys != latest else { return }
        latest = keys
        if waiting.count == Self.limit {
            waiting = []
        }
        waiting.append(keys)
    }

    /// The next state to apply now, at `cycles` of emulated time, if it is due.
    mutating func next(at cycles: UInt64) -> Set<C64KeyID>? {
        guard !waiting.isEmpty else { return nil }
        if let changedAt, cycles < changedAt + Self.holdCycles {
            return nil
        }
        changedAt = cycles
        return waiting.removeFirst()
    }

    /// For a new machine, whose cycle count starts again. Keys still held stay held.
    mutating func restart() {
        waiting = latest.isEmpty ? [] : [latest]
        changedAt = nil
    }
}
