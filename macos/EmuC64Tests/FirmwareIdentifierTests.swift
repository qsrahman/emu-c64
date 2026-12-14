import XCTest

@testable import EmuC64

final class FirmwareIdentifierTests: TemporaryDirectoryTestCase {
    private func file(_ size: Int, basic: Bool = false) throws -> URL {
        var bytes = Data(count: size)
        if basic {
            bytes.replaceSubrange(4..<12, with: Data("CBMBASIC".utf8))
        }
        let url = temporary.appending(path: "\(size)-\(basic).bin")
        try bytes.write(to: url)
        return url
    }

    func testRolesBySizeAndContent() throws {
        XCTAssertEqual(FirmwareIdentifier.role(of: try file(4096)), .chargen)
        XCTAssertEqual(FirmwareIdentifier.role(of: try file(8192, basic: true)), .basic)
        XCTAssertEqual(FirmwareIdentifier.role(of: try file(8192)), .kernal)
        XCTAssertEqual(FirmwareIdentifier.role(of: try file(16384)), .drive1541)
        XCTAssertNil(FirmwareIdentifier.role(of: try file(16384, basic: true)))
        XCTAssertNil(FirmwareIdentifier.role(of: try file(100)))
        XCTAssertNil(FirmwareIdentifier.role(of: temporary))
    }
}
