import XCTest

@testable import EmuC64

@MainActor
final class DebuggerTests: TemporaryDirectoryTestCase {
    private var data: URL { temporary.appending(path: "emu-c64") }

    private func makeRunningModel() async throws -> AppModel {
        let model = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        for role in FirmwareRole.allCases where role.isRequired {
            let url = data.appending(path: "roms").appending(path: role.defaultRelativePath)
            try FileManager.default.createDirectory(
                at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            try SyntheticFirmware.bytes(for: role).write(to: url)
        }
        await model.powerOn()
        XCTAssertNil(model.actionError)
        try await wait { model.emulator.status.cycles > 50_000 }
        return model
    }

    /// The status and the debugger's copy arrive on the main queue after a command returns.
    private func wait(_ condition: () -> Bool) async throws {
        for _ in 0..<4000 where !condition() {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertTrue(condition())
    }

    func testABreakpointPausesAndAStepMovesOn() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        let emulator = model.emulator
        await debugger.open()
        try await wait { emulator.debug != nil }

        // The synthetic machine loops somewhere: break where it is.
        await model.togglePause()
        try await wait { emulator.status.paused && emulator.debug?.cycles == emulator.status.cycles }
        let address = try XCTUnwrap(emulator.debug?.instructionAddress)
        emulator.toggleBreakpoint(address)
        await model.togglePause()
        try await wait { emulator.status.stoppedByDebugger }
        XCTAssertTrue(emulator.status.paused)
        XCTAssertEqual(emulator.status.pc, address)

        let cycles = try XCTUnwrap(emulator.debug?.cycles)
        await debugger.step(.instruction)
        try await wait { (emulator.debug?.cycles ?? 0) > cycles }
        XCTAssertTrue(emulator.status.paused)
        XCTAssertFalse(emulator.status.stoppedByDebugger)

        await debugger.step(.cycle)
        try await wait { emulator.debug?.cycles == emulator.status.cycles }

        emulator.clearBreakpoints()
        await model.togglePause()
        try await wait { !emulator.status.paused }
    }

    func testMemoryIsWrittenSearchedAndTraced() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        let emulator = model.emulator
        await model.togglePause()
        await debugger.open()
        await debugger.show { $0.memoryAddress = 0xC000 }
        await debugger.write(0x5A, at: 0xC100)
        await debugger.write(0xA5, at: 0xC101)
        await debugger.find([0x5A, 0xA5])
        XCTAssertEqual(debugger.request.memoryAddress, 0xC100)
        try await wait { emulator.debug?.memory.starts(with: [0x5A, 0xA5]) == true }
        XCTAssertEqual(emulator.debug?.memory.count, DebugRequest.memoryBytes)

        await debugger.show { $0.trace = true }
        await debugger.step(.instruction)
        try await wait { emulator.debug?.trace.isEmpty == false }
        XCTAssertFalse(try XCTUnwrap(emulator.debug?.chips).isEmpty)

        await debugger.close()
        XCTAssertNil(emulator.debug)
    }

    func testBreakpointsOutliveThePower() async throws {
        let model = try await makeRunningModel()
        await model.togglePause()
        await model.debugger.step(.instruction)
        try await wait { model.emulator.status.paused }
        let address = model.emulator.status.pc
        model.emulator.toggleBreakpoint(address)
        await model.powerOff()
        await model.powerOn()
        try await wait { model.emulator.status.stoppedByDebugger }
        XCTAssertEqual(model.emulator.status.pc, address)
    }

    func testLabelFiles() {
        let labels = LabelFile.parse(
            """
            al C:e5cd .get_key
            al 0810 start
            chrout = $ffd2
            ; a comment
            al C:zzzz .bad
            junk
            """)
        XCTAssertEqual(labels, [0xE5CD: "get_key", 0x0810: "start", 0xFFD2: "chrout"])
    }

    func testInstructionsShowNamesForAddresses() throws {
        let model = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        let file = temporary.appending(path: "labels.txt")
        try Data("chrout = $ffd2\nzp = $00fb\n".utf8).write(to: file)
        model.debugger.loadLabels(from: file)
        XCTAssertEqual(model.debugger.named("JSR $FFD2"), "JSR chrout")
        XCTAssertEqual(model.debugger.named("LDA ($FB),Y"), "LDA (zp),Y")
        // An immediate value is not an address.
        XCTAssertEqual(model.debugger.named("LDA #$FB"), "LDA #$FB")
        XCTAssertEqual(model.debugger.named("JSR $1234"), "JSR $1234")
        XCTAssertEqual(DebuggerModel.number(" $c000 "), 0xC000)
        XCTAssertNil(DebuggerModel.number("12345"))
    }
}
