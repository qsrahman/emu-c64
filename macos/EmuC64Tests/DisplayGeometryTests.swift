import XCTest

@testable import EmuC64

final class DisplayGeometryTests: XCTestCase {
    private let source = CGSize(width: 384, height: 272)

    func testFitKeepsTheShapeAndCentres() {
        let rect = DisplayGeometry.viewport(
            in: CGSize(width: 1920, height: 1080), source: source, pixelAspect: 1,
            integerScaling: false)
        XCTAssertEqual(rect.height, 1080)
        XCTAssertEqual(rect.width, (384 * 1080.0 / 272).rounded())
        XCTAssertEqual(rect.midX, 960, accuracy: 1)
    }

    func testIntegerScalingUsesWholeMultiplesOfEmulatedLines() {
        let rect = DisplayGeometry.viewport(
            in: CGSize(width: 1920, height: 1080), source: source, pixelAspect: 0.9365,
            integerScaling: true)
        XCTAssertEqual(rect.height, 272 * 3)
        XCTAssertEqual(rect.width, (384 * 0.9365 * 3).rounded())
    }

    func testTooSmallOrEmptyViews() {
        let small = DisplayGeometry.viewport(
            in: CGSize(width: 100, height: 100), source: source, pixelAspect: 1,
            integerScaling: true)
        XCTAssertEqual(small.width, 100)  // smaller than 1x: shrink rather than crop
        XCTAssertEqual(
            DisplayGeometry.viewport(
                in: .zero, source: source, pixelAspect: 1, integerScaling: false), .zero)
    }
}
