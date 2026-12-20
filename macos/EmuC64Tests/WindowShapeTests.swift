import XCTest

@testable import EmuC64

@MainActor
final class WindowShapeTests: XCTestCase {
    func testTheWindowFitsThePictureWithTheStatusBarUnderIt() async throws {
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 900, height: 500),
            styleMask: [.titled, .resizable, .fullSizeContentView], backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        let view = EmulatorView(frame: .zero, device: nil)
        // As in the app: the picture's view fills the window but for the status bar under it.
        let content = try XCTUnwrap(window.contentView)
        view.frame = NSRect(x: 0, y: 24, width: 900, height: content.frame.height - 24)
        view.autoresizingMask = [.width, .height]
        content.addSubview(view)

        view.pictureSize = CGSize(width: 360, height: 270)
        try await Task.sleep(for: .milliseconds(50))

        XCTAssertFalse(window.styleMask.contains(.fullSizeContentView))
        XCTAssertEqual(view.frame.width / view.frame.height, 4.0 / 3, accuracy: 0.01)
        XCTAssertEqual(content.frame.height - view.frame.height, 24)
        window.close()
    }
}
