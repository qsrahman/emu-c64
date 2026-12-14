import MetalKit
import XCTest

@testable import EmuC64

final class DisplayRendererTests: XCTestCase {
    func testFrameIsClearedToTheClearColor() throws {
        guard let renderer = DisplayRenderer() else { throw XCTSkip("no Metal device") }
        let description = MTLTextureDescriptor.texture2DDescriptor(
            pixelFormat: DisplayRenderer.pixelFormat, width: 4, height: 4, mipmapped: false)
        description.usage = .renderTarget
        description.storageMode = .shared
        let texture = try XCTUnwrap(renderer.device.makeTexture(descriptor: description))
        // Start from a non-black image so a pass that does nothing fails.
        let region = MTLRegionMake2D(0, 0, 4, 4)
        var pixels = [UInt8](repeating: 0x7F, count: 64)
        texture.replace(region: region, mipmapLevel: 0, withBytes: pixels, bytesPerRow: 16)

        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = texture
        let commands = try XCTUnwrap(renderer.encode(pass))
        commands.commit()
        commands.waitUntilCompleted()

        texture.getBytes(&pixels, bytesPerRow: 16, from: region, mipmapLevel: 0)
        XCTAssertEqual(pixels, Array(repeating: [0, 0, 0, 255], count: 16).flatMap(\.self))
    }
}
