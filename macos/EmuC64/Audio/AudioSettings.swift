struct AudioSettings: Equatable, Sendable {
    var enabled = true
    var muted = false
    /// 0 to 1. Applied by the Mac, not by the SID.
    var volume = 0.8

    init() {}

    init(_ configuration: Configuration.Audio?) {
        enabled = configuration?.enabled ?? true
        muted = configuration?.muted ?? false
        volume = min(max(configuration?.volume ?? 0.8, 0), 1)
    }

    var configuration: Configuration.Audio {
        Configuration.Audio(enabled: enabled, muted: muted, volume: volume)
    }

    var gain: Float { muted ? 0 : Float(volume) }
}
