import MetalKit

/// Clears the display. Frame upload arrives with the VIC-II in Phase 3.
final class DisplayRenderer: NSObject, MTKViewDelegate {
    static let pixelFormat = MTLPixelFormat.bgra8Unorm
    static let clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)

    let device: MTLDevice
    private let commandQueue: MTLCommandQueue

    init?(device: MTLDevice? = MTLCreateSystemDefaultDevice()) {
        guard let device, let commandQueue = device.makeCommandQueue() else { return nil }
        self.device = device
        self.commandQueue = commandQueue
    }

    /// Encodes one frame into `pass` and returns the uncommitted command buffer.
    func encode(_ pass: MTLRenderPassDescriptor) -> MTLCommandBuffer? {
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].storeAction = .store
        pass.colorAttachments[0].clearColor = Self.clearColor
        guard let commands = commandQueue.makeCommandBuffer(),
            let encoder = commands.makeRenderCommandEncoder(descriptor: pass)
        else { return nil }
        encoder.endEncoding()
        return commands
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

    func draw(in view: MTKView) {
        guard let pass = view.currentRenderPassDescriptor, let drawable = view.currentDrawable,
            let commands = encode(pass)
        else { return }
        commands.present(drawable)
        commands.commit()
    }
}
