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

    func testSavingPathsKeepsOtherKeys() throws {
        try Data(
            #"{"schema_version": 1, "video": {"crt": true}, "paths": {"x": 1, "basic_rom": "a"}}"#
                .utf8
        ).write(to: file)
        try ConfigurationStore.save(paths: .init(kernalROM: "/k"), to: temporary)
        let object = try XCTUnwrap(
            JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? [String: Any])
        XCTAssertNotNil(object["video"])
        let paths = try XCTUnwrap(object["paths"] as? [String: Any])
        XCTAssertEqual(paths["kernal_rom"] as? String, "/k")
        XCTAssertNil(paths["basic_rom"], "a cleared override is removed")
        XCTAssertEqual(paths["x"] as? Int, 1)
    }

    func testSavingNeverOverwritesAnUnusableFile() throws {
        for text in ["not json", #"{"schema_version": 2}"#] {
            try Data(text.utf8).write(to: file)
            XCTAssertThrowsError(try ConfigurationStore.save(paths: .init(), to: temporary))
            XCTAssertEqual(try String(contentsOf: file, encoding: .utf8), text)
        }
    }

    func testSavingWritesThroughASymlink() throws {
        let target = temporary.appending(path: "real.json")
        try Data(#"{"schema_version": 1}"#.utf8).write(to: target)
        try FileManager.default.createSymbolicLink(at: file, withDestinationURL: target)
        try ConfigurationStore.save(paths: .init(romDirectory: "/r"), to: temporary)
        XCTAssertNoThrow(
            try FileManager.default.destinationOfSymbolicLink(atPath: file.path))
        XCTAssertTrue(try String(contentsOf: target, encoding: .utf8).contains("/r"))
    }

    func testMachineModelComesFromTheFileAndBadValuesAreReported() throws {
        let ntsc = try load(
            #"{"schema_version": 1, "machine": {"video_standard": "NTSC", "sid_model": "8580"}}"#)
        XCTAssertNil(ntsc.diagnostic)
        XCTAssertEqual(
            MachineModel(ntsc.configuration.machine), MachineModel(isNTSC: true, is8580: true))

        let bad = try load(#"{"schema_version": 1, "machine": {"video_standard": "SECAM"}}"#)
        XCTAssertEqual(bad.diagnostic?.contains("SECAM"), true)
        XCTAssertEqual(MachineModel(bad.configuration.machine), MachineModel())
    }

    func testScreenEffectsReadTheirNamesAndUnknownOnesMeanOff() throws {
        for effect in CRTEffect.allCases {
            let loaded = try load(
                #"{"schema_version": 1, "video": {"crt_effect": "\#(effect.rawValue)"}}"#)
            XCTAssertEqual(DisplaySettings(loaded.configuration.video).effect, effect)
        }
        let unknown = try load(#"{"schema_version": 1, "video": {"crt_effect": "curvature"}}"#)
        XCTAssertEqual(DisplaySettings(unknown.configuration.video).effect, .off)
        XCTAssertEqual(CRTEffect.allCases.map(\.shaderValue), [0, 1, 2, 3])
    }

    func testEffectStrengthIsKeptWithinItsRange() throws {
        let strong = try load(#"{"schema_version": 1, "video": {"crt_strength": 7}}"#)
        XCTAssertEqual(DisplaySettings(strong.configuration.video).effectStrength, 1.0)
        let weak = try load(#"{"schema_version": 1, "video": {"crt_strength": -3}}"#)
        XCTAssertEqual(DisplaySettings(weak.configuration.video).effectStrength, 0.2)
        let middle = try load(#"{"schema_version": 1, "video": {"crt_strength": 0.5}}"#)
        XCTAssertEqual(DisplaySettings(middle.configuration.video).effectStrength, 0.5)
        XCTAssertEqual(DisplaySettings(nil).effectStrength, 1.0)
    }
}
