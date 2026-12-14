import MetalKit
import SwiftUI

/// Hosts the `MTKView`. It redraws only when invalidated: there are no frames to animate yet.
struct MetalDisplayView: NSViewRepresentable {
    let renderer: DisplayRenderer

    func makeNSView(context: Context) -> MTKView {
        let view = MTKView(frame: .zero, device: renderer.device)
        view.colorPixelFormat = DisplayRenderer.pixelFormat
        view.isPaused = true
        view.enableSetNeedsDisplay = true
        view.delegate = renderer  // weak; the parent view owns the renderer
        return view
    }

    func updateNSView(_ view: MTKView, context: Context) {
        view.needsDisplay = true
    }

    static func dismantleNSView(_ view: MTKView, coordinator: ()) {
        view.delegate = nil
    }
}
