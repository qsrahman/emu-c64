/// Converts elapsed host time into CPU cycles, carrying the fraction of a cycle forward.
struct PacingAccumulator {
    /// The most host time made up in one go, so a stall does not turn into a burst.
    static let catchUpLimit = Duration.milliseconds(100)

    private static let nanosecondsPerSecond: UInt64 = 1_000_000_000
    /// In cycle-nanoseconds, always below one second's worth.
    private var remainder: UInt64 = 0

    /// `capped` means time was dropped: the machine is not keeping up, or was stalled.
    mutating func cycles(for elapsed: Duration, clockHz: UInt32) -> (cycles: UInt64, capped: Bool) {
        let capped = elapsed > Self.catchUpLimit
        let time = min(max(elapsed, .zero), Self.catchUpLimit).components
        let nanoseconds =
            UInt64(time.seconds) * Self.nanosecondsPerSecond
            + UInt64(time.attoseconds / 1_000_000_000)
        let total = nanoseconds * UInt64(clockHz) + remainder
        remainder = total % Self.nanosecondsPerSecond
        return (total / Self.nanosecondsPerSecond, capped)
    }
}
