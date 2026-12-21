import C64Core
import MetalKit
import XCTest

@testable import EmuC64

@MainActor
final class DisplayRendererTests: XCTestCase {
    private var frames: FrameExchange!
    private var renderer: DisplayRenderer!

    override func setUp() async throws {
        frames = try FrameExchange()
        guard MTLCreateSystemDefaultDevice() != nil else { throw XCTSkip("no Metal device") }
        renderer = try XCTUnwrap(DisplayRenderer(frames: frames))
    }

    /// Runs a synthetic machine long enough to publish a few frames.
    private func publishFrame() throws {
        let machine = try Machine(model: MachineModel(), frames: frames)
        var program = SyntheticFirmware.bytes(for: .kernal)
        // Red border, and the display on: until then the border covers the whole screen.
        // LDA #$02 : STA $D020 : LDA #$1B : STA $D011 : LDA #$08 : STA $D016 : JMP *
        program.replaceSubrange(
            0..<18,
            with: [
                0xA9, 0x02, 0x8D, 0x20, 0xD0, 0xA9, 0x1B, 0x8D, 0x11, 0xD0,
                0xA9, 0x08, 0x8D, 0x16, 0xD0, 0x4C, 0x0F, 0xE0,
            ])
        for image in SyntheticFirmware.images {
            let bytes = image.role == .kernal ? program : image.bytes
            try machine.load(FirmwareImage(role: image.role, bytes: bytes, sha256: image.sha256))
        }
        try machine.powerOn()
        try machine.run(cycles: 3 * 63 * 312)
    }

    private func draw(width: Int, height: Int) throws -> [UInt8] {
        let description = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: DisplayRenderer.pixelFormat, width: width, height: height,
            mipmapped: false)
        description.usage = .renderTarget
        description.storageMode = .shared
        let texture = try XCTUnwrap(renderer.device.makeTexture(descriptor: description))
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = texture
        let commands = try XCTUnwrap(
            renderer.encode(pass, size: CGSize(width: width, height: height)))
        commands.commit()
        commands.waitUntilCompleted()
        var pixels = [UInt8](repeating: 0x7F, count: width * height * 4)
        texture.getBytes(
            &pixels, bytesPerRow: width * 4, from: MTLRegionMake2D(0, 0, width, height),
            mipmapLevel: 0)
        return pixels
    }

    private func pixel(_ pixels: [UInt8], _ x: Int, _ y: Int, width: Int) -> [UInt8] {
        Array(pixels[(y * width + x) * 4..<(y * width + x) * 4 + 4])
    }

    func testNothingPublishedOrMachineOffDrawsBlack() throws {
        renderer.showsPicture = true
        renderer.update()
        XCTAssertEqual(try pixel(draw(width: 8, height: 8), 4, 4, width: 8), [0, 0, 0, 255])
        try publishFrame()
        renderer.update()
        renderer.showsPicture = false
        XCTAssertEqual(try pixel(draw(width: 8, height: 8), 4, 4, width: 8), [0, 0, 0, 255])
    }

    func testCopyingAFrameTouchesNoTextureAndDrawingUploadsIt() throws {
        try publishFrame()
        renderer.showsPicture = true
        renderer.update()
        XCTAssertNotEqual(renderer.lastFrame.sequence, 0)
        XCTAssertEqual(renderer.lastFrame.stride, renderer.lastFrame.pixels.count / renderer.lastFrame.height)
        // A screenshot only asks for the copy: the textures the GPU may be reading stay as they are.
        XCTAssertEqual(renderer.uploadedSequence, 0)
        _ = try draw(width: 8, height: 8)
        XCTAssertEqual(renderer.uploadedSequence, renderer.lastFrame.sequence)
        // The same picture is not uploaded again.
        let uploaded = renderer.uploadedSequence
        _ = try draw(width: 8, height: 8)
        XCTAssertEqual(renderer.uploadedSequence, uploaded)
    }

    func testFrameIsCopiedAndDrawnLetterboxed() throws {
        try publishFrame()
        renderer.showsPicture = true
        renderer.update()
        XCTAssertEqual(renderer.lastFrame.width, 416)
        XCTAssertEqual(renderer.lastFrame.height, 286)
        // A very wide target: the picture is centred with black on both sides.
        let width = 1200
        let pixels = try draw(width: width, height: 272)
        XCTAssertEqual(pixel(pixels, 5, 136, width: width), [0, 0, 0, 255])
        // Pepto red, 0x68372B, as BGRA.
        XCTAssertEqual(pixel(pixels, 600 - 170, 136, width: width), [0x2B, 0x37, 0x68, 255])
        // The text window's background is color 0: black.
        XCTAssertEqual(pixel(pixels, 600, 136, width: width), [0, 0, 0, 255])
    }

    func testScreenshotCropsToTheChosenBorderAndNeverOverwrites() throws {
        try publishFrame()
        renderer.update()
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: folder) }

        let date = Date(timeIntervalSince1970: 0)
        let first = try Screenshot.save(
            renderer.lastFrame, border: .none, to: folder, date: date)
        let second = try Screenshot.save(
            renderer.lastFrame, border: .normal, to: folder, date: date)
        XCTAssertNotEqual(first, second)
        let source = try XCTUnwrap(CGImageSourceCreateWithURL(second as CFURL, nil))
        let image = try XCTUnwrap(CGImageSourceCreateImageAtIndex(source, 0, nil))
        XCTAssertEqual(image.width, 384)
        XCTAssertEqual(image.height, 272)
        XCTAssertThrowsError(try Screenshot.save(CapturedFrame(), border: .none, to: folder))
    }

    func testFramesPublishedBetweenTwoTakenAreSkipped() {
        XCTAssertEqual(DisplayRenderer.skipped(after: 0, taking: 7), 0)
        XCTAssertEqual(DisplayRenderer.skipped(after: 7, taking: 8), 0)
        XCTAssertEqual(DisplayRenderer.skipped(after: 7, taking: 10), 2)
        // A new machine starts counting again.
        XCTAssertEqual(DisplayRenderer.skipped(after: 900, taking: 3), 0)
    }
}
