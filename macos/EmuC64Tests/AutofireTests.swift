import XCTest

@testable import EmuC64

final class AutofireTests: XCTestCase {
    private let held: JoystickSwitches = [.fire, .left]

    func testHeldFireIsPressedAndReleasedInEmulatedTime() {
        var autofire = Autofire()
        // Ten shots a second at 1 MHz: 50,000 cycles down, 50,000 up.
        func at(_ cycles: UInt64) -> JoystickSwitches {
            autofire.apply(to: held, shotsPerSecond: 10, cycles: cycles, clockHz: 1_000_000)
        }
        XCTAssertEqual(at(7), held)
        XCTAssertEqual(at(50_006), held)
        XCTAssertEqual(at(50_007), .left)
        XCTAssertEqual(at(100_006), .left)
        XCTAssertEqual(at(100_007), held)
        // A new machine counts from nothing again.
        XCTAssertEqual(at(3), held)
    }

    func testReleasingFireStartsAgainAndNoRateLeavesItAlone() {
        var autofire = Autofire()
        _ = autofire.apply(to: held, shotsPerSecond: 10, cycles: 0, clockHz: 1_000_000)
        XCTAssertEqual(
            autofire.apply(to: .left, shotsPerSecond: 10, cycles: 10, clockHz: 1_000_000), .left)
        XCTAssertEqual(
            autofire.apply(to: held, shotsPerSecond: 10, cycles: 60_000, clockHz: 1_000_000), held)
        XCTAssertEqual(
            autofire.apply(to: held, shotsPerSecond: 0, cycles: 120_000, clockHz: 1_000_000), held)
    }

    func testSettingsAreClampedAndSaved() {
        var settings = InputSettings()
        XCTAssertFalse(settings.autofire)
        settings.autofire = true
        settings.autofireRate = 20
        XCTAssertEqual(InputSettings(settings.configuration), settings)
        XCTAssertEqual(InputSettings(.init(autofireRate: 99)).autofireRate, 25)
        XCTAssertEqual(InputSettings(.init(autofireRate: 0)).autofireRate, 1)
    }

    @MainActor
    func testTheDropSideChoosesWhatHappens() {
        XCTAssertEqual(FileDropDelegate.choice(at: 10, width: 500), .run)
        XCTAssertEqual(FileDropDelegate.choice(at: 400, width: 500), .load)
    }
}
