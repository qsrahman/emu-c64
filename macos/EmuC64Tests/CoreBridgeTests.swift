import C64Core
import XCTest

@testable import EmuC64

final class CoreBridgeTests: XCTestCase {
    func testSwiftCallsTheCoreBuiltAsC17() {
        let info = CoreInfo.current()
        XCTAssertEqual(info.apiVersion, UInt32(C64_CORE_API_VERSION))
        XCTAssertEqual(info.version, "0.1.0")
        XCTAssertEqual(info.cStandard, 201710)
    }
}
