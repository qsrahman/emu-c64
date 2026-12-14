import CoreGraphics

/// Where the picture goes in the view.
enum DisplayGeometry {
    /// Width of a C64 pixel relative to its height on a period display.
    static func pixelAspect(isNTSC: Bool) -> Double {
        isNTSC ? 0.75 : 0.9365
    }

    /// The largest centred rectangle in `view` with the picture's shape. With integer scaling,
    /// every emulated line covers the same whole number of host pixels.
    static func viewport(
        in view: CGSize, source: CGSize, pixelAspect: Double, integerScaling: Bool
    ) -> CGRect {
        guard view.width > 0, view.height > 0, source.width > 0, source.height > 0 else {
            return .zero
        }
        let width = source.width * pixelAspect
        var scale = min(view.width / width, view.height / source.height)
        if integerScaling && scale >= 1 {
            scale = scale.rounded(.down)
        }
        let size = CGSize(width: width * scale, height: source.height * scale)
        return CGRect(
            x: ((view.width - size.width) / 2).rounded(.down),
            y: ((view.height - size.height) / 2).rounded(.down),
            width: size.width.rounded(), height: size.height.rounded())
    }
}
