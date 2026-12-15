import C64Core
import MetalKit

// Keep in step with Uniforms in Display.metal.
private struct DisplayUniforms {
    var origin: SIMD2<Float>
    var size: SIMD2<Float>
    var texture: SIMD2<Float>
    var effect: Float
    var strength: Float
}

/// A copy of one frame, owned on the Swift side.
struct CapturedFrame: Equatable {
    var pixels = Data()
    var width = 0
    var height = 0
    var display = CGRect.zero
    var bordered = CGRect.zero
    var sequence: UInt64 = 0

    func crop(for border: BorderChoice) -> CGRect {
        switch border {
        case .none: display
        case .normal: bordered
        case .full: CGRect(x: 0, y: 0, width: width, height: height)
        }
    }
}

/// Presents the emulator's frames. It copies the newest one into its own memory and draws that.
@MainActor
final class DisplayRenderer: NSObject, MTKViewDelegate {
    static let pixelFormat = MTLPixelFormat.bgra8Unorm
    static let clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
    /// Textures in rotation, so one the GPU may still be reading is not overwritten.
    private static let textureCount = 3

    let device: MTLDevice
    var settings = DisplaySettings()
    var isNTSC = false
    /// False shows black: the machine is off.
    var showsPicture = false

    private let frames: FrameExchange
    private let commandQueue: MTLCommandQueue
    private let pipeline: MTLRenderPipelineState
    private let nearest: MTLSamplerState
    private let linear: MTLSamplerState
    private let textures: [MTLTexture]
    private var textureIndex = 0
    private(set) var lastFrame = CapturedFrame()

    init?(frames: FrameExchange, device: MTLDevice? = MTLCreateSystemDefaultDevice()) {
        guard let device, let commandQueue = device.makeCommandQueue(),
            let library = device.makeDefaultLibrary()
        else { return nil }
        let descriptor = MTLRenderPipelineDescriptor()
        descriptor.vertexFunction = library.makeFunction(name: "displayVertex")
        descriptor.fragmentFunction = library.makeFunction(name: "displayFragment")
        descriptor.colorAttachments[0].pixelFormat = Self.pixelFormat
        let sampling = MTLSamplerDescriptor()
        guard let pipeline = try? device.makeRenderPipelineState(descriptor: descriptor),
            let nearest = device.makeSamplerState(descriptor: sampling)
        else { return nil }
        sampling.minFilter = .linear
        sampling.magFilter = .linear
        let size = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: Self.pixelFormat, width: Int(C64_FRAME_MAX_WIDTH),
            height: Int(C64_FRAME_MAX_HEIGHT), mipmapped: false)
        let textures = (0..<Self.textureCount).compactMap { _ in
            device.makeTexture(descriptor: size)
        }
        guard let linear = device.makeSamplerState(descriptor: sampling),
            textures.count == Self.textureCount
        else { return nil }

        self.device = device
        self.frames = frames
        self.commandQueue = commandQueue
        self.pipeline = pipeline
        self.nearest = nearest
        self.linear = linear
        self.textures = textures
    }

    /// The shape of the picture as shown. Before the first frame, a PAL picture with its border.
    var pictureSize: CGSize {
        let source =
            lastFrame.sequence == 0
            ? CGSize(width: 384, height: 272) : lastFrame.crop(for: settings.border).size
        return CGSize(
            width: source.width * DisplayGeometry.pixelAspect(isNTSC: isNTSC),
            height: source.height)
    }

    /// Takes a newer frame if there is one, releasing the lease before drawing.
    func update() {
        frames.withLatestFrame { frame in
            guard frame.sequence != lastFrame.sequence, let pixels = frame.pixels else { return }
            let count = Int(frame.stride) * Int(frame.height)
            lastFrame = CapturedFrame(
                pixels: Data(bytes: pixels, count: count), width: Int(frame.width),
                height: Int(frame.height), display: CGRect(frame.display),
                bordered: CGRect(frame.bordered), sequence: frame.sequence)
            textureIndex = (textureIndex + 1) % Self.textureCount
            textures[textureIndex].replace(
                region: MTLRegionMake2D(0, 0, lastFrame.width, lastFrame.height), mipmapLevel: 0,
                withBytes: pixels, bytesPerRow: Int(frame.stride))
        }
    }

    /// Encodes the current picture into `pass`, `size` pixels large, and returns the uncommitted
    /// command buffer.
    func encode(_ pass: MTLRenderPassDescriptor, size: CGSize) -> MTLCommandBuffer? {
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].storeAction = .store
        pass.colorAttachments[0].clearColor = Self.clearColor
        guard let commands = commandQueue.makeCommandBuffer(),
            let encoder = commands.makeRenderCommandEncoder(descriptor: pass)
        else { return nil }
        defer { encoder.endEncoding() }
        guard showsPicture, lastFrame.sequence != 0 else { return commands }

        let crop = lastFrame.crop(for: settings.border)
        let target = DisplayGeometry.viewport(
            in: size, source: crop.size,
            pixelAspect: DisplayGeometry.pixelAspect(isNTSC: isNTSC),
            integerScaling: settings.integerScaling)
        guard !target.isEmpty else { return commands }
        var uniforms = DisplayUniforms(
            origin: SIMD2(Float(crop.minX), Float(crop.minY)),
            size: SIMD2(Float(crop.width), Float(crop.height)),
            texture: SIMD2(Float(C64_FRAME_MAX_WIDTH), Float(C64_FRAME_MAX_HEIGHT)),
            effect: settings.effect.shaderValue,
            strength: Float(settings.effectStrength))
        encoder.setViewport(
            MTLViewport(
                originX: target.minX, originY: target.minY, width: target.width,
                height: target.height, znear: 0, zfar: 1))
        encoder.setRenderPipelineState(pipeline)
        encoder.setVertexBytes(&uniforms, length: MemoryLayout<DisplayUniforms>.stride, index: 0)
        encoder.setFragmentBytes(&uniforms, length: MemoryLayout<DisplayUniforms>.stride, index: 0)
        encoder.setFragmentTexture(textures[textureIndex], index: 0)
        encoder.setFragmentSamplerState(settings.smoothing ? linear : nearest, index: 0)
        encoder.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
        return commands
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

    func draw(in view: MTKView) {
        update()
        (view as? EmulatorView)?.pictureSize = pictureSize
        guard let pass = view.currentRenderPassDescriptor, let drawable = view.currentDrawable,
            let commands = encode(pass, size: view.drawableSize)
        else { return }
        commands.present(drawable)
        commands.commit()
    }
}

extension CGRect {
    init(_ rect: C64Rect) {
        self.init(
            x: Int(rect.x), y: Int(rect.y), width: Int(rect.width), height: Int(rect.height))
    }
}
