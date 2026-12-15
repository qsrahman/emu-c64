/// Turns a held fire button into a stream of shots. It counts emulated time, so that pause and warp
/// keep the shots in step with the game.
struct Autofire {
    /// When the button went down.
    private var since: UInt64?

    /// What the machine's port is told at `cycles`, given what is held: fire is pressed for the
    /// first half of each shot and released for the second.
    mutating func apply(
        to held: JoystickSwitches, shotsPerSecond: Int, cycles: UInt64, clockHz: UInt32
    ) -> JoystickSwitches {
        guard shotsPerSecond > 0, held.contains(.fire) else {
            since = nil
            return held
        }
        // A cycle count below the start is a new machine's.
        let start = since.map { min($0, cycles) } ?? cycles
        since = start
        let half = max(UInt64(clockHz) / UInt64(2 * shotsPerSecond), 1)
        return (cycles - start) / half % 2 == 0 ? held : held.subtracting(.fire)
    }
}
