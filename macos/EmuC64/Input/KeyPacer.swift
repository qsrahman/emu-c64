/// Spaces out changes to what is held (keys, or joystick switches) in emulated time, so that
/// software, which reads them sixty times a second, sees every one. Without this a quick press and
/// release would both land between two reads, and typing fast would lose letters.
struct StatePacer<State: Equatable> {
    /// Cycles each state is held: a little over the KERNAL's scan interval of about 16,400.
    static var holdCycles: UInt64 { 20_000 }
    /// About 500 characters typed faster than they can be delivered, far beyond any typist. Past it
    /// only the newest state is kept, so that a runaway source cannot grow the queue for ever.
    private static var limit: Int { 1024 }

    private let empty: State
    private var waiting: [State] = []
    private var latest: State
    private var changedAt: UInt64?

    /// `empty` is nothing held, which is what a machine starts with.
    init(empty: State) {
        self.empty = empty
        latest = empty
    }

    var isIdle: Bool { waiting.isEmpty }

    mutating func push(_ keys: State) {
        guard keys != latest else { return }
        latest = keys
        if waiting.count == Self.limit {
            waiting = []
        }
        waiting.append(keys)
    }

    /// The next state to apply now, at `cycles` of emulated time, if it is due.
    mutating func next(at cycles: UInt64) -> State? {
        guard !waiting.isEmpty else { return nil }
        if let changedAt, cycles < changedAt + Self.holdCycles {
            return nil
        }
        changedAt = cycles
        return waiting.removeFirst()
    }

    /// For a new machine, whose cycle count starts again. Keys still held stay held.
    mutating func restart() {
        waiting = latest == empty ? [] : [latest]
        changedAt = nil
    }
}

typealias KeyPacer = StatePacer<Set<C64KeyID>>

extension StatePacer where State == Set<C64KeyID> {
    init() { self.init(empty: []) }
}

/// What is held on joystick ports 1 and 2.
typealias JoystickPacer = StatePacer<[JoystickSwitches]>

extension StatePacer where State == [JoystickSwitches] {
    init() { self.init(empty: [JoystickSwitches(), JoystickSwitches()]) }
}
