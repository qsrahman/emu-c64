import XCTest

@testable import EmuC64

final class ConfigurationTests: TemporaryDirectoryTestCase {
    private var file: URL { temporary.appending(path: "config.json") }

    private func load(_ json: String) throws -> ConfigurationStore.Loaded {
        try Data(json.utf8).write(to: file)
        let loaded = ConfigurationStore.load(from: temporary)
        XCTAssertEqual(try String(contentsOf: file, encoding: .utf8), json, "file was rewritten")
        return loaded
    }

    func testMissingFileIsCreatedWithDefaults() throws {
        let first = ConfigurationStore.load(from: temporary)
        XCTAssertEqual(first, .init(configuration: .default, diagnostic: nil))
        XCTAssertEqual(ConfigurationStore.load(from: temporary), first)
        let text = try String(contentsOf: file, encoding: .utf8)
        XCTAssertTrue(text.contains("\"schema_version\" : 1"), text)
    }

    func testPartialFileAndUnknownKeysAreAccepted() throws {
        let loaded = try load(
            #"{"schema_version": 1, "video": {}, "paths": {"rom_directory": "/r"}}"#)
        XCTAssertNil(loaded.diagnostic)
        XCTAssertEqual(loaded.configuration.paths?.romDirectory, "/r")
        XCTAssertNil(loaded.configuration.paths?.basicROM)
    }

    func testUnusableFilesGiveDefaultsAndADiagnostic() throws {
        for json in [
            "not json", "{}", #"{"schema_version": 2, "paths": 5}"#,
            #"{"schema_version": 1, "paths": {"rom_directory": 3}}"#,
        ] {
            let loaded = try load(json)
            XCTAssertEqual(loaded.configuration, .default, json)
            XCTAssertNotNil(loaded.diagnostic, json)
        }
    }

    func testDanglingSymlinkIsReportedAndKept() throws {
        let target = temporary.appending(path: "missing/config.json").path
        try FileManager.default.createSymbolicLink(atPath: file.path, withDestinationPath: target)
        let loaded = ConfigurationStore.load(from: temporary)
        XCTAssertEqual(loaded.configuration, .default)
        XCTAssertNotNil(loaded.diagnostic)
        XCTAssertEqual(
            try FileManager.default.destinationOfSymbolicLink(atPath: file.path), target)
    }

    func testTildeInAPathIsReported() throws {
        for key in ["rom_directory", "basic_rom", "drive1541_rom"] {
            let loaded = try load(#"{"schema_version": 1, "paths": {"\#(key)": "~/roms"}}"#)
            XCTAssertEqual(loaded.diagnostic?.contains(key), true, key)
        }
    }
}
