import XCTest

@testable import EmuC64

@MainActor
final class WindowShapeTests: XCTestCase {
    func testTheWindowTakesThePicturesShape() async throws {
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 900, height: 500),
            styleMask: [.titled, .resizable, .fullSizeContentView], backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        let view = EmulatorView(frame: .zero, device: nil)
        window.contentView?.addSubview(view)

        view.pictureSize = CGSize(width: 360, height: 270)
        try await Task.sleep(for: .milliseconds(50))

        XCTAssertEqual(window.contentAspectRatio, CGSize(width: 360, height: 270))
        XCTAssertFalse(window.styleMask.contains(.fullSizeContentView))
        let content = try XCTUnwrap(window.contentView).frame.size
        XCTAssertEqual(content.width / content.height, 4.0 / 3, accuracy: 0.01)
        window.close()
    }
}
