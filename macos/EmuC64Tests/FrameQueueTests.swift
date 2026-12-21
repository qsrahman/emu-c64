import XCTest

@testable import EmuC64

final class FrameQueueTests: XCTestCase {
    private func frame(_ sequence: UInt64) -> CapturedFrame {
        CapturedFrame(sequence: sequence)
    }

    func testFramesComeOutInOrder() {
        var queue = FrameQueue()
        XCTAssertNil(queue.next())
        XCTAssertEqual(queue.push(frame(1)), 0)
        XCTAssertEqual(queue.push(frame(2)), 0)
        XCTAssertEqual(queue.next()?.sequence, 1)
        XCTAssertEqual(queue.next()?.sequence, 2)
        XCTAssertNil(queue.next())
    }

    func testAFrameLostBeforeItWasTakenIsCounted() {
        var queue = FrameQueue()
        XCTAssertEqual(queue.push(frame(7)), 0)
        XCTAssertEqual(queue.push(frame(10)), 2)
    }

    func testAFullQueueDropsItsOldestFrame() {
        var queue = FrameQueue()
        XCTAssertEqual(queue.push(frame(1)), 0)
        XCTAssertEqual(queue.push(frame(2)), 0)
        XCTAssertEqual(queue.push(frame(3)), 1)
        XCTAssertEqual(queue.next()?.sequence, 2)
        XCTAssertEqual(queue.next()?.sequence, 3)
    }

    func testANewMachineStartsCountingAgain() {
        var queue = FrameQueue()
        XCTAssertEqual(queue.push(frame(900)), 0)
        XCTAssertEqual(queue.push(frame(3)), 0)
        XCTAssertEqual(queue.next()?.sequence, 3)
        XCTAssertNil(queue.next())
    }

    /// An NTSC machine (59.83 frames a second) on a 60 Hz display, its frames up to 2.5 ms early or
    /// late. Showing only the newest frame loses one when two arrive between draws; the queue loses
    /// none, and the display shows a frame twice only as often as it runs ahead of the machine.
    func testAJitteryNTSCMachineOnA60HzDisplayLosesNoFrames() {
        let published = 6000
        let machinePeriod = 1.0 / 59.826
        let displayPeriod = 1.0 / 60.0
        var seed: UInt64 = 12345
        func jitter() -> Double {
            seed = seed &* 6_364_136_223_846_793_005 &+ 1_442_695_040_888_963_407
            return (Double(seed >> 33) / Double(1 << 31) - 0.5) * 0.005
        }
        let publishes = (1...published).map { (Double($0) * machinePeriod + jitter(), UInt64($0)) }
            .sorted { $0.0 < $1.0 }
        let end = Double(published) * machinePeriod

        var queue = FrameQueue()
        var queuedLost = 0
        var queuedRepeats = 0
        var newestOnly: UInt64 = 0
        var shown: UInt64 = 0
        var newestLost = 0
        var next = 0
        var draw = 0.0
        while draw < end {
            while next < publishes.count, publishes[next].0 <= draw {
                queuedLost += queue.push(frame(publishes[next].1))
                newestOnly = publishes[next].1
                next += 1
            }
            if queue.next() == nil { queuedRepeats += 1 }
            if newestOnly > shown {
                if shown != 0 { newestLost += Int(newestOnly - shown - 1) }
                shown = newestOnly
            }
            draw += displayPeriod
        }
        XCTAssertEqual(queuedLost, 0)
        XCTAssertLessThan(queuedRepeats, 40)
        XCTAssertGreaterThan(newestLost, published / 100, "the old policy loses frames here")
    }
}
