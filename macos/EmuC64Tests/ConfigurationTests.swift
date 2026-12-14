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
}
