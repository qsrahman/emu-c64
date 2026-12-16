import MetalKit
import SwiftUI

/// Hosts the `MTKView`. While the machine runs it redraws at the display's rate; otherwise only
/// when something changes.
struct MetalDisplayView: NSViewRepresentable {
    let renderer: DisplayRenderer
    let input: InputController
    /// Not read here: the renderer has its own copy. A change makes SwiftUI update the view.
    let settings: DisplaySettings
    let animating: Bool
    /// The cycle count while paused. Not read: a step changes it, which redraws the picture.
    let pausedAt: UInt64
    /// What VoiceOver reads as the display's value.
    let summary: String

    func makeNSView(context: Context) -> EmulatorView {
        let view = EmulatorView(frame: .zero, device: renderer.device)
        view.input = input
        view.colorPixelFormat = DisplayRenderer.pixelFormat
        view.preferredFramesPerSecond = 60
        view.delegate = renderer  // weak; AppModel owns the renderer
        return view
    }

    func updateNSView(_ view: EmulatorView, context: Context) {
        view.statusSummary = summary
        view.isPaused = !animating
        view.enableSetNeedsDisplay = !animating
        view.needsDisplay = true
    }

    static func dismantleNSView(_ view: EmulatorView, coordinator: ()) {
        view.isPaused = true
        view.delegate = nil
    }
}
