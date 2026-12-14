/// Keeps the sample ring about half a tenth of a second full although the emulator's clock and the
/// audio device's never quite agree, by asking the SID for very slightly more or fewer samples.
enum AudioPacing {
    /// The largest change to the sample rate: half a percent, well below what is audible.
    static let limit = 0.005

    static func targetFill(sampleRate: UInt32) -> Int {
        Int(sampleRate) / 20  // 50 ms
    }

    static func correctedRate(sampleRate: UInt32, fill: Int) -> UInt32 {
        guard sampleRate > 0 else { return 0 }
        let target = Double(targetFill(sampleRate: sampleRate))
        let error = min(max((target - Double(fill)) / target, -1), 1)
        return UInt32((Double(sampleRate) * (1 + limit * error)).rounded())
    }
}
