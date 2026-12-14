import XCTest

@testable import EmuC64

final class FirmwareInspectorTests: TemporaryDirectoryTestCase {
    private var file: URL { temporary.appending(path: "rom.bin") }

    func testMissingFile() {
        let (report, image) = FirmwareInspector.inspect(.basic, at: file)
        XCTAssertEqual(report.status, .missing)
        XCTAssertNil(image)
    }

    func testWrongSizeIsReportedWithBothSizes() throws {
        try Data(count: 100).write(to: file)
        let (report, image) = FirmwareInspector.inspect(.chargen, at: file)
        XCTAssertEqual(report.status, .invalid("must be 4096 bytes"))
        XCTAssertEqual(report.size, 100)
        XCTAssertNil(image)
    }

    func testDirectoryIsInvalid() {
        let (report, _) = FirmwareInspector.inspect(.basic, at: temporary)
        XCTAssertEqual(report.status, .invalid("not a regular file"))
    }

    func testUnknownFingerprintIsUsableAndKnownOneIsNamed() throws {
        let bytes = SyntheticFirmware.bytes(for: .basic)
        try bytes.write(to: file)
        let (unknown, image) = FirmwareInspector.inspect(.basic, at: file)
        XCTAssertEqual(unknown.status, .unrecognized)
        XCTAssertEqual(image?.bytes, bytes)
        let digest = try XCTUnwrap(unknown.sha256)
        XCTAssertEqual(digest.count, 32)

        let (known, _) = FirmwareInspector.inspect(
            .basic, at: file, knownRevisions: [digest.hex: "test image"])
        XCTAssertEqual(known.status, .valid(revision: "test image"))
    }

    func testSymlinkIsFollowed() throws {
        try SyntheticFirmware.bytes(for: .basic).write(to: file)
        let link = temporary.appending(path: "link.rom")
        try FileManager.default.createSymbolicLink(at: link, withDestinationURL: file)
        XCTAssertTrue(FirmwareInspector.inspect(.basic, at: link).report.isUsable)
    }

    func testDriveROMSizeIsNotFixedButIsBounded() throws {
        try Data(count: 16384).write(to: file)
        XCTAssertTrue(FirmwareInspector.inspect(.drive1541, at: file).report.isUsable)
        try Data(count: 100_000).write(to: file)
        XCTAssertFalse(FirmwareInspector.inspect(.drive1541, at: file).report.isUsable)
    }
}
