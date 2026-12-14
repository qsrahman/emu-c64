import XCTest

@testable import EmuC64

final class PacingAccumulatorTests: XCTestCase {
    func testFractionsOfACycleAreCarriedForward() {
        var pacing = PacingAccumulator()
        var total: UInt64 = 0
        // 1000 steps of 1 ms must add up to exactly one second of PAL cycles.
        for _ in 0..<1000 {
            total += pacing.cycles(for: .milliseconds(1), clockHz: 985_248).cycles
        }
        XCTAssertEqual(total, 985_248)
    }

    func testAStallIsCappedAndReported() {
        var pacing = PacingAccumulator()
        let result = pacing.cycles(for: .seconds(5), clockHz: 1_000_000)
        XCTAssertEqual(result.cycles, 100_000)
        XCTAssertTrue(result.capped)
        XCTAssertFalse(pacing.cycles(for: .milliseconds(100), clockHz: 1_000_000).capped)
        XCTAssertEqual(pacing.cycles(for: .milliseconds(-5), clockHz: 1_000_000).cycles, 0)
    }
}
