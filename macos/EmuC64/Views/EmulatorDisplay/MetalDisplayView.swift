import MetalKit
import SwiftUI

/// Hosts the `MTKView`. While the machine runs it redraws at the display's rate; otherwise only
/// when something changes.
struct MetalDisplayView: NSViewRepresentable {
    let renderer: DisplayRenderer
    /// Not read here: the renderer has its own copy. A change makes SwiftUI update the view.
    let settings: DisplaySettings
    let animating: Bool

    func makeNSView(context: Context) -> MTKView {
        let view = MTKView(frame: .zero, device: renderer.device)
        view.colorPixelFormat = DisplayRenderer.pixelFormat
        view.preferredFramesPerSecond = 60
        view.delegate = renderer  // weak; AppModel owns the renderer
        return view
    }

    func updateNSView(_ view: MTKView, context: Context) {
        view.isPaused = !animating
        view.enableSetNeedsDisplay = !animating
        view.needsDisplay = true
    }

    static func dismantleNSView(_ view: MTKView, coordinator: ()) {
        view.isPaused = true
        view.delegate = nil
    }
}
