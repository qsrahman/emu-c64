import XCTest

@testable import EmuC64

@MainActor
final class AppModelTests: TemporaryDirectoryTestCase {
    private var data: URL { temporary.appending(path: "emu-c64") }

    private func makeModel() -> AppModel {
        AppModel(environment: [:], applicationSupport: temporary)
    }

    private func writeROMs(under root: URL) throws {
        for role in FirmwareRole.allCases where role.isRequired {
            let url = root.appending(path: role.defaultRelativePath)
            try FileManager.default.createDirectory(
                at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            try SyntheticFirmware.bytes(for: role).write(to: url)
        }
    }

    /// The status arrives on the main queue after the command returns.
    private func waitFor(
        _ model: AppModel, _ condition: (MachineStatus) -> Bool
    ) async throws {
        for _ in 0..<200 where !condition(model.emulator.status) {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertTrue(condition(model.emulator.status), "\(model.emulator.status)")
    }

    func testStartsWithoutFirmwareAndSaysWhatIsMissing() async {
        let model = makeModel()
        XCTAssertEqual(model.diagnostics, [])
        XCTAssertEqual(model.firmware.map(\.status), Array(repeating: .missing, count: 4))

        await model.powerOn()
        let error = model.actionError ?? ""
        for name in ["BASIC", "KERNAL", "Character generator", "c64/kernal.rom"] {
            XCTAssertTrue(error.contains(name), error)
        }
        XCTAssertFalse(error.contains("1541"), error)
        model.emulator.shutdown()
    }

    func testPowerPauseResetAndOff() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        await model.powerOn()
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.powered && $0.cycles > 50_000 }
        XCTAssertEqual(model.emulator.status.pc & 0xFF00, 0xE000)

        await model.togglePause()
        try await waitFor(model) { $0.paused }
        let cycles = model.emulator.status.cycles
        try await Task.sleep(for: .milliseconds(150))
        XCTAssertEqual(model.emulator.status.cycles, cycles)

        await model.togglePause()
        try await waitFor(model) { !$0.paused && $0.cycles > cycles }
        await model.reset()
        XCTAssertNil(model.actionError)
        await model.powerOff()
        try await waitFor(model) { !$0.powered }
        model.emulator.shutdown()
        model.emulator.shutdown()
        await model.powerOn()
        XCTAssertNotNil(model.actionError, "commands after shutdown must fail")
    }

    func testChosenFolderIsSavedAndUsed() async throws {
        let elsewhere = temporary.appending(path: "my roms")
        try writeROMs(under: elsewhere)
        let model = makeModel()
        model.setROMDirectory(elsewhere)
        XCTAssertNil(model.actionError)
        XCTAssertTrue(model.firmware.filter(\.role.isRequired).allSatisfy(\.isUsable))
        model.emulator.shutdown()

        let again = makeModel()
        XCTAssertEqual(again.romDirectory?.path, elsewhere.path)
        again.setROMDirectory(nil)
        XCTAssertEqual(again.romDirectory?.path, data.appending(path: "roms").path)
        again.emulator.shutdown()
    }
}
