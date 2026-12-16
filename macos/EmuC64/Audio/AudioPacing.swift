/// Keeps the sample ring about half a tenth of a second full although the emulator's clock and the
/// audio device's never quite agree, by asking the SID for very slightly more or fewer samples.
enum AudioPacing {
    /// The largest change to the sample rate: half a percent, well below what is audible.
    static let limit = 0.005

    static func targetFill(sampleRate: UInt32) -> Int {
        Int(sampleRate) / 20  // 50 ms
    }

    /// The rate to give the SID, which counts in the machine's own time: at half speed it has to
    /// make twice the samples for each second of that. The pitch follows the speed, as on tape.
    static func emulatedRate(_ deviceRate: UInt32, speed: Int) -> UInt32 {
        UInt32(UInt64(deviceRate) * 100 / UInt64(speed))
    }

    static func correctedRate(sampleRate: UInt32, fill: Int) -> UInt32 {
        guard sampleRate > 0 else { return 0 }
        let target = Double(targetFill(sampleRate: sampleRate))
        let error = min(max((target - Double(fill)) / target, -1), 1)
        return UInt32((Double(sampleRate) * (1 + limit * error)).rounded())
    }
}
