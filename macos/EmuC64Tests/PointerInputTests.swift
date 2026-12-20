import XCTest

@testable import EmuC64

@MainActor
final class PointerInputTests: XCTestCase {
    private var sent: [InputState] = []
    private var moves: [[Int]] = []
    private var input: InputController!

    override func setUp() async throws {
        sent = []
        moves = []
        input = InputController(
            send: { [self] in sent.append($0) }, sendMouseMove: { [self] in moves.append([$0, $1, $2]) })
    }

    private func use(port1: PortDevice = .none, port2: PortDevice = .none, reversed: Bool = false) {
        var settings = InputSettings()
        settings.port1 = port1
        settings.port2 = port2
        settings.paddlesReversed = reversed
        input.apply(settings)
    }

    func testAMouseOnlyMovesTheMachineOnceCaptured() {
        use(port2: .mouse)
        input.mouseMoved(dx: 10, dy: 10)
        XCTAssertTrue(moves.isEmpty)
        input.setMouseCaptured(true)
        XCTAssertTrue(input.mouseCaptured)
        input.mouseMoved(dx: 10, dy: -6)
        XCTAssertEqual(moves, [[2, 0, 0], [2, 5, -3]], "a first report on capture, then one count for each two points")
    }

    func testPartCountsAddUpInsteadOfBeingLost() {
        use(port1: .mouse)
        input.setMouseCaptured(true)
        for _ in 0..<4 { input.mouseMoved(dx: 1, dy: 0) }
        XCTAssertEqual(Array(moves.dropFirst()), [[1, 1, 0], [1, 1, 0]])
    }

    func testCapturingNeedsAMouseOnAPort() {
        use(port2: .controller)
        input.setMouseCaptured(true)
        XCTAssertFalse(input.mouseCaptured)
        use(port2: .mouse)
        input.setMouseCaptured(true)
        XCTAssertTrue(input.mouseCaptured)
        // Taking the mouse off its port gives the pointer back.
        var handed: Bool?
        input.captureHandler = { handed = $0 }
        use(port2: .none)
        XCTAssertFalse(input.mouseCaptured)
        XCTAssertEqual(handed, false)
    }

    func testMouseButtonsAreFireAndUpAndReleaseWithTheCapture() {
        use(port2: .mouse)
        input.mouseButton(left: true)
        XCTAssertEqual(input.state.port2, [], "not captured, so not a mouse")
        input.setMouseCaptured(true)
        input.mouseButton(left: true, right: true)
        XCTAssertEqual(input.state.port2, [.fire, .up])
        input.releaseAll()
        XCTAssertFalse(input.mouseCaptured)
        XCTAssertEqual(input.state.port2, [])
    }

    func testPaddlesFollowThePointerAndTheirButtonsAreLeftAndRight() {
        use(port1: .paddles)
        input.pointerMoved(to: CGPoint(x: 1, y: 0))
        XCTAssertEqual(input.state.paddles1, PaddleValues(x: 255, y: 0))
        XCTAssertNil(input.state.paddles2)
        input.pointerMoved(to: CGPoint(x: 0.5, y: 2))
        XCTAssertEqual(input.state.paddles1, PaddleValues(x: 128, y: 255), "clamped to the picture")
        input.mouseButton(left: true)
        XCTAssertEqual(input.state.port1, [.left])
        input.mouseButton(right: true)
        XCTAssertEqual(input.state.port1, [.left, .right])
        XCTAssertTrue(sent.contains { $0.paddles1?.x == 255 }, "the machine is told as it moves")
    }

    func testReversedPaddlesTurnTheOtherWay() {
        use(port2: .paddles, reversed: true)
        input.pointerMoved(to: CGPoint(x: 1, y: 0))
        XCTAssertEqual(input.state.paddles2, PaddleValues(x: 0, y: 255))
    }

    func testTheNewDevicesAreSavedByName() {
        var settings = InputSettings()
        settings.port1 = .mouse
        settings.port2 = .paddles
        settings.paddlesReversed = true
        let loaded = InputSettings(settings.configuration)
        XCTAssertEqual(loaded, settings)
        XCTAssertEqual(settings.configuration.port1, "mouse")
    }
}

@MainActor
final class WindowFitTests: XCTestCase {
    func testTheWindowFitsThePictureWithTheStatusBarUnderIt() {
        let picture = CGSize(width: 384, height: 272)
        let content = CGSize(width: 900, height: 568)
        XCTAssertEqual(
            EmulatorView.contentSize(
                fitting: content, view: 544, picture: picture, keepingWidth: false),
            CGSize(width: 768, height: 568))
        XCTAssertEqual(
            EmulatorView.contentSize(
                fitting: content, view: 544, picture: picture, keepingWidth: true),
            CGSize(width: 900, height: 662))
    }
}
