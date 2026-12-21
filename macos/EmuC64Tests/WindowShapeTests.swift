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

@MainActor
final class DisplayRateTests: XCTestCase {
    func testThePictureIsDrawnAsOftenAsTheDisplayRefreshes() throws {
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 400, height: 300), styleMask: [.titled],
            backing: .buffered, defer: true)
        window.isReleasedWhenClosed = false
        let view = EmulatorView(frame: window.contentLayoutRect, device: nil)
        window.contentView?.addSubview(view)
        let screen = try XCTUnwrap(window.screen ?? NSScreen.main)
        XCTAssertEqual(view.preferredFramesPerSecond, screen.maximumFramesPerSecond)
        window.close()
    }
}

@MainActor
final class WindowPlacerTests: XCTestCase {
    private let screen = CGRect(x: 0, y: 0, width: 1440, height: 875)

    func testAWindowIsCenteredOverTheMainOne() {
        let main = CGRect(x: 100, y: 100, width: 800, height: 600)
        XCTAssertEqual(
            WindowPlacer.origin(of: CGSize(width: 400, height: 300), over: main, within: screen),
            CGPoint(x: 300, y: 250))
    }

    func testAWindowStaysOnTheScreen() {
        let main = CGRect(x: 0, y: 0, width: 400, height: 300)
        XCTAssertEqual(
            WindowPlacer.origin(of: CGSize(width: 1000, height: 640), over: main, within: screen),
            CGPoint(x: 0, y: 0))
        // Too tall: the title bar stays in reach.
        XCTAssertEqual(
            WindowPlacer.origin(of: CGSize(width: 400, height: 900), over: main, within: screen).y,
            -25)
    }
    func testOnlyTheMainWindowIsRestoredAtTheNextLaunch() {
        func window(_ id: String) -> NSWindow {
            let window = NSWindow(
                contentRect: .zero, styleMask: [.titled], backing: .buffered, defer: true)
            window.identifier = NSUserInterfaceItemIdentifier(id)
            return window
        }
        let main = window("main")
        let debugger = window("debugger")
        WindowPlacer.excludeFromRestoration(main)
        WindowPlacer.excludeFromRestoration(debugger)
        XCTAssertTrue(main.isRestorable)
        XCTAssertFalse(debugger.isRestorable)
    }
}
