enum PaletteChoice: String, CaseIterable, Sendable {
    case pepto, colodore

    var title: String {
        switch self {
        case .pepto: "Pepto"
        case .colodore: "Colodore"
        }
    }
}

/// How much of the picture around the 320×200 text window is shown.
enum BorderChoice: String, CaseIterable, Sendable {
    case none, normal, full

    var title: String {
        switch self {
        case .none: "Hidden"
        case .normal: "Normal"
        case .full: "Full"
        }
    }
}

/// A screen effect drawn over the picture. The raw value is what the configuration file holds.
enum CRTEffect: String, CaseIterable, Sendable {
    case off, scanlines, crt, curved

    var title: String {
        switch self {
        case .off: "Off"
        case .scanlines: "Scanlines"
        case .crt: "CRT (scanlines, phosphor mask, vignette)"
        case .curved: "Curved CRT (adds a rounded screen and glow)"
        }
    }

    /// What the shader is told: 0 for none.
    var shaderValue: Float {
        switch self {
        case .off: 0
        case .scanlines: 1
        case .crt: 2
        case .curved: 3
        }
    }
}

/// How the frame is presented. None of this changes what is emulated.
struct DisplaySettings: Equatable, Sendable {
    var integerScaling = false
    var smoothing = false
    var effect = CRTEffect.off
    /// How strong the effect is, from `strengthRange`.
    var effectStrength = 1.0
    static let strengthRange = 0.2...1.0
    var palette = PaletteChoice.pepto
    var border = BorderChoice.normal

    init() {}

    /// Unknown or missing values mean the defaults.
    init(_ configuration: Configuration.Video?) {
        integerScaling = configuration?.integerScaling ?? false
        smoothing = configuration?.smoothing ?? false
        effect = configuration?.crtEffect.flatMap(CRTEffect.init) ?? .off
        effectStrength = (configuration?.crtStrength ?? 1.0).clamped(to: Self.strengthRange)
        palette = configuration?.palette.flatMap(PaletteChoice.init) ?? .pepto
        border = configuration?.border.flatMap(BorderChoice.init) ?? .normal
    }

    var configuration: Configuration.Video {
        Configuration.Video(
            integerScaling: integerScaling, smoothing: smoothing,
            crtEffect: effect.rawValue, crtStrength: effectStrength, palette: palette.rawValue,
            border: border.rawValue)
    }
}

extension Double {
    /// NaN becomes the lower bound.
    fileprivate func clamped(to range: ClosedRange<Double>) -> Double {
        isNaN ? range.lowerBound : min(max(self, range.lowerBound), range.upperBound)
    }
}
