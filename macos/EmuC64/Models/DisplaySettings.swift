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

/// How the frame is presented. None of this changes what is emulated.
struct DisplaySettings: Equatable, Sendable {
    var integerScaling = false
    var smoothing = false
    var scanlines = false
    var palette = PaletteChoice.pepto
    var border = BorderChoice.normal

    init() {}

    /// Unknown or missing values mean the defaults.
    init(_ configuration: Configuration.Video?) {
        integerScaling = configuration?.integerScaling ?? false
        smoothing = configuration?.smoothing ?? false
        scanlines = configuration?.crtEffect == "scanlines"
        palette = configuration?.palette.flatMap(PaletteChoice.init) ?? .pepto
        border = configuration?.border.flatMap(BorderChoice.init) ?? .normal
    }

    var configuration: Configuration.Video {
        Configuration.Video(
            integerScaling: integerScaling, smoothing: smoothing,
            crtEffect: scanlines ? "scanlines" : "off", palette: palette.rawValue,
            border: border.rawValue)
    }
}
