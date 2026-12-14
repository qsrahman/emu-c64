import XCTest

@testable import EmuC64

final class FirmwarePathsTests: XCTestCase {
    private let data = URL(filePath: "/Users/me/Application Support/emu-c64")

    func testMissingAndEmptyValuesMeanTheDefaults() {
        for paths in [nil, Configuration.Paths(romDirectory: "", basicROM: "")] {
            let firmware = FirmwarePaths(dataDirectory: data, paths: paths)
            XCTAssertEqual(firmware.romDirectory.path, "\(data.path)/roms")
            for role in FirmwareRole.allCases {
                XCTAssertEqual(
                    firmware.url(for: role).path,
                    "\(data.path)/roms/\(role.defaultRelativePath)")
            }
        }
    }

    func testRelativeRootAndOverride() {
        let firmware = FirmwarePaths(
            dataDirectory: data,
            paths: .init(romDirectory: "my roms", kernalROM: "other/kernal.bin"))
        XCTAssertEqual(firmware.romDirectory.path, "\(data.path)/my roms")
        XCTAssertEqual(firmware.url(for: .kernal).path, "\(data.path)/my roms/other/kernal.bin")
    }

    func testAbsoluteRootAndOverride() {
        let firmware = FirmwarePaths(
            dataDirectory: data, paths: .init(romDirectory: "/roms", chargenROM: "/x/char.bin"))
        XCTAssertEqual(firmware.url(for: .basic).path, "/roms/c64/basic.rom")
        XCTAssertEqual(firmware.url(for: .chargen).path, "/x/char.bin")
    }
}
