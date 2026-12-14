import XCTest

@testable import EmuC64

final class DataDirectoryTests: TemporaryDirectoryTestCase {
    private var support: URL { temporary.appending(path: "Application Support") }

    private func prepare(_ environment: [String: String] = [:]) throws -> DataDirectory {
        try DataDirectory.prepare(environment: environment, applicationSupport: support)
    }

    func testDefaultLayoutIsCreatedWithoutROMFiles() throws {
        let directory = try prepare()
        XCTAssertEqual(directory.url.path, support.appending(path: "emu-c64").path)
        XCTAssertFalse(directory.usingOverride)
        XCTAssertEqual(directory.diagnostics, [])
        for name in DataDirectory.subdirectories {
            XCTAssertTrue(isDirectory(directory.url.appending(path: name)), name)
        }
        for role in FirmwareRole.allCases {
            let rom = directory.url.appending(path: "roms/\(role.defaultRelativePath)")
            XCTAssertFalse(FileManager.default.fileExists(atPath: rom.path))
        }
    }

    func testPreparingAgainKeepsUserFiles() throws {
        let note = try prepare().url.appending(path: "roms/README.txt")
        try Data("mine".utf8).write(to: note)
        _ = try prepare()
        XCTAssertEqual(try String(contentsOf: note, encoding: .utf8), "mine")
    }

    func testAbsoluteOverrideWithSpacesIsUsed() throws {
        let home = temporary.appending(path: "my data")
        let directory = try prepare([DataDirectory.overrideVariable: home.path])
        XCTAssertTrue(directory.usingOverride)
        XCTAssertEqual(directory.url.path, home.path)
        XCTAssertTrue(isDirectory(home.appending(path: "roms/c64")))
        XCTAssertFalse(FileManager.default.fileExists(atPath: support.path))
    }

    func testRelativeEmptyAndTildeOverridesFallBack() throws {
        for value in ["relative/dir", "", "~/emu"] {
            let directory = try prepare([DataDirectory.overrideVariable: value])
            XCTAssertFalse(directory.usingOverride, value)
            XCTAssertEqual(directory.url.path, support.appending(path: "emu-c64").path)
            XCTAssertEqual(directory.diagnostics.count, 1, value)
        }
    }

    func testUnusableOverrideFallsBack() throws {
        let file = temporary.appending(path: "a file")
        try Data().write(to: file)
        let directory = try prepare([DataDirectory.overrideVariable: file.path])
        XCTAssertFalse(directory.usingOverride)
        XCTAssertEqual(directory.diagnostics.count, 1)
    }

    func testThrowsWhenTheDefaultCannotBeCreated() throws {
        try Data().write(to: support)
        XCTAssertThrowsError(try prepare())
    }

    private func setPermissions(_ permissions: Int, _ url: URL) throws {
        try FileManager.default.setAttributes(
            [.posixPermissions: permissions], ofItemAtPath: url.path)
    }

    func testReadOnlyOverrideWithItsFoldersFallsBack() throws {
        let home = temporary.appending(path: "home")
        let environment = [DataDirectory.overrideVariable: home.path]
        _ = try prepare(environment)
        try setPermissions(0o555, home)
        defer { try? setPermissions(0o755, home) }

        let directory = try prepare(environment)
        XCTAssertFalse(directory.usingOverride)
        XCTAssertEqual(directory.diagnostics.count, 1)
    }

    func testReadOnlyROMFolderWithoutTheNoteIsAccepted() throws {
        let home = temporary.appending(path: "home")
        let environment = [DataDirectory.overrideVariable: home.path]
        _ = try prepare(environment)
        let roms = home.appending(path: "roms")
        try FileManager.default.removeItem(at: roms.appending(path: "README.txt"))
        try setPermissions(0o555, roms)
        defer { try? setPermissions(0o755, roms) }

        XCTAssertTrue(try prepare(environment).usingOverride)
        XCTAssertNoThrow(try prepare())
    }
}
