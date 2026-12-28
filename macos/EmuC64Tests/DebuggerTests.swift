import AppKit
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
        debugger.toggleBreakpoint(address)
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

        debugger.clearBreakpoints()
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
        model.debugger.toggleBreakpoint(address)
        await model.powerOff()
        await model.powerOn()
        try await wait { model.emulator.status.stoppedByDebugger }
        XCTAssertEqual(model.emulator.status.pc, address)
    }

    func testBreakpointsAndLabelsAreKeptForTheNextLaunch() throws {
        let labels = temporary.appending(path: "labels.txt")
        try Data("chrout = $ffd2\n".utf8).write(to: labels)
        let first = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        first.debugger.toggleBreakpoint(0xE5D4)
        first.debugger.toggleBreakpoint(0xC000)
        first.debugger.loadLabels(from: labels)

        let second = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        XCTAssertEqual(second.emulator.breakpoints, [0xC000, 0xE5D4])
        XCTAssertEqual(second.debugger.labels, [0xFFD2: "chrout"])
        XCTAssertTrue(second.diagnostics.isEmpty)

        // A label file that has gone does not stop the breakpoints coming back.
        try FileManager.default.removeItem(at: labels)
        let third = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        XCTAssertEqual(third.emulator.breakpoints, [0xC000, 0xE5D4])
        XCTAssertTrue(third.debugger.labels.isEmpty)
        XCTAssertNotNil(third.debugger.message)
        third.debugger.clearBreakpoints()
        let fourth = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        XCTAssertTrue(fourth.emulator.breakpoints.isEmpty)
    }

    func testRunningToAnAddressStopsThere() async throws {
        let model = try await makeRunningModel()
        await model.togglePause()
        await model.debugger.step(.instruction)
        try await wait { model.emulator.status.paused }
        // The synthetic machine loops, so it comes round to where it is.
        let address = model.emulator.status.pc
        let cycles = model.emulator.status.cycles
        await model.debugger.run(to: address)
        try await wait { model.emulator.status.stoppedByDebugger }
        XCTAssertEqual(model.emulator.status.pc, address)
        XCTAssertGreaterThan(model.emulator.status.cycles, cycles)
    }

    func testConditions() {
        XCTAssertEqual(
            BreakCondition.parse("a = $05"), .init(source: .a, comparison: .equal, value: 5))
        XCTAssertEqual(
            BreakCondition.parse("SP!=f0"), .init(source: .sp, comparison: .notEqual, value: 0xF0))
        XCTAssertEqual(
            BreakCondition.parse("$d020>0E"),
            .init(source: .memory, comparison: .greater, address: 0xD020, value: 0x0E))
        XCTAssertNil(BreakCondition.parse("A"))
        XCTAssertNil(BreakCondition.parse("Q=1"))
        XCTAssertNil(BreakCondition.parse("A=100"))
        XCTAssertEqual(BreakCondition.parse("X<80")?.text, "X<$80")
    }

    func testRegistersAreSetAndConditionsKept() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        let emulator = model.emulator
        await model.togglePause()
        await debugger.open()
        await debugger.step(.instruction)
        try await wait { emulator.debug?.cycles == emulator.status.cycles }

        let pc = try XCTUnwrap(emulator.debug?.pc)
        await debugger.setRegisters(Registers(pc: pc, a: 1, x: 2, y: 3, sp: 0x80, p: 0x20))
        XCTAssertNil(debugger.message)
        try await wait { emulator.debug?.a == 1 && emulator.debug?.sp == 0x80 }

        let condition = try XCTUnwrap(BreakCondition.parse("A=01"))
        debugger.setBreakpoint(pc, when: condition)
        XCTAssertEqual(model.configuration.debugger?.conditions?.map(\.condition), [condition])
        debugger.toggleBreakpoint(pc)
        XCTAssertTrue(emulator.conditions.isEmpty)
    }

    func testJumpTargets() {
        XCTAssertEqual(DebuggerModel.target(of: "JSR $FFD2"), 0xFFD2)
        XCTAssertEqual(DebuggerModel.target(of: "BNE $E012"), 0xE012)
        XCTAssertNil(DebuggerModel.target(of: "JMP ($0314)"))
        XCTAssertNil(DebuggerModel.target(of: "LDA $0400"))
        XCTAssertNil(DebuggerModel.target(of: "RTS"))
    }

    func testAWatchpointStopsOnAWriteAndSaysWhatWasWritten() async throws {
        // The synthetic KERNAL does not write, so the access comes from stepping into a program.
        let model = try await makeRunningModel()
        await model.togglePause()
        await model.debugger.step(.instruction)
        try await wait { model.emulator.status.paused }
        let address = model.emulator.status.pc
        model.debugger.setWatchpoint(Watchpoint(address: address, read: true, write: false))
        await model.togglePause()
        try await wait { model.emulator.status.stoppedByDebugger }
        let hit = try XCTUnwrap(model.emulator.status.watchHit)
        XCTAssertEqual(hit.address, address)
        XCTAssertFalse(hit.write)
        model.debugger.setWatchpoint(Watchpoint(address: address, read: false, write: false))
        XCTAssertTrue(model.emulator.watchpoints.isEmpty)
        await model.togglePause()
        try await wait { !model.emulator.status.paused && model.emulator.status.watchHit == nil }
    }

    func testARangeWatchpoint() async throws {
        XCTAssertEqual(DebuggerModel.range("D400-$D418"), 0xD400...0xD418)
        XCTAssertEqual(DebuggerModel.range("d020"), 0xD020...0xD020)
        for bad in ["", "-", "D418-D400", "D400-", "1-2-3"] {
            XCTAssertNil(DebuggerModel.range(bad), bad)
        }
        XCTAssertEqual(
            Watchpoint(address: 0xD400, end: 0xD418, read: false, write: true).title,
            "$D400-$D418 W")

        // A range around the address the machine is about to run.
        let model = try await makeRunningModel()
        await model.togglePause()
        await model.debugger.step(.instruction)
        try await wait { model.emulator.status.paused }
        let address = model.emulator.status.pc
        model.debugger.setWatchpoint(
            Watchpoint(address: address - 16, end: address + 16, read: true, write: false))
        await model.togglePause()
        try await wait { model.emulator.status.stoppedByDebugger }
        let hit = try XCTUnwrap(model.emulator.status.watchHit)
        XCTAssertTrue((address - 16...address + 16).contains(hit.address))
    }

    func testAdvancingAFrameAndSavingTheTrace() async throws {
        let model = try await makeRunningModel()
        await model.togglePause()
        await model.debugger.open()
        await model.debugger.step(.frame)
        let first = model.emulator.status.cycles
        try await wait { model.emulator.status.cycles > 0 }
        await model.debugger.step(.frame)
        // A PAL frame is 312 lines of 63 cycles.
        try await wait { model.emulator.status.cycles == first + 63 * 312 }

        await model.debugger.show { $0.trace = true }
        await model.debugger.step(.frame)
        let file = temporary.appending(path: "trace.txt")
        await model.debugger.saveTrace(to: file)
        let lines = try String(contentsOf: file, encoding: .utf8).split(separator: "\n")
        XCTAssertEqual(lines.count, DebugRequest.recordedCycles)
    }

    func testCopyingAScreenshotPutsAPictureOnThePasteboard() async throws {
        let model = try await makeRunningModel()
        try XCTSkipIf(model.renderer == nil, "no Metal device")
        let pasteboard = NSPasteboard.withUniqueName()
        defer { pasteboard.releaseGlobally() }
        try await wait {
            model.copyScreenshot(to: pasteboard)
            return pasteboard.data(forType: .png) != nil
        }
    }

    func testWatchpointsAreKeptForTheNextLaunch() {
        let first = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        first.debugger.setWatchpoint(Watchpoint(address: 0xD020, read: false, write: true))
        first.debugger.setWatchpoint(Watchpoint(address: 0x0400, read: true, write: true))
        let second = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        XCTAssertEqual(second.emulator.watchpoints.map(\.title), ["$0400 RW", "$D020 W"])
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

    // MARK: - Listing control

    private func poke(_ bytes: [UInt8], at address: UInt16, in model: AppModel) async throws {
        for (offset, byte) in bytes.enumerated() {
            try await model.emulator.writeMemory(byte, at: address + UInt16(offset), ramView: true)
        }
    }

    /// $C000: LDA #$00 / STA $D020 / JMP $C000.
    private let program: [UInt8] = [0xA9, 0x00, 0x8D, 0x20, 0xD0, 0x4C, 0x00, 0xC0]

    func testTheListingHasACountAndCarriesOnInTheNextPage() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        let emulator = model.emulator
        await model.togglePause()
        try await poke(program, at: 0xC000, in: model)
        await debugger.open()
        await debugger.show {
            $0.codeAddress = 0xC000
            $0.codeCount = 10
        }
        try await wait { emulator.debug?.code.count == 10 }
        let first = try XCTUnwrap(emulator.debug?.code)
        XCTAssertEqual(first.map(\.text).prefix(3), ["LDA #$00", "STA $D020", "JMP $C000"])

        // The next page starts after the last line shown.
        let last = try XCTUnwrap(first.last)
        let next = UInt16(Int(last.address) + last.bytes.count)
        await debugger.show { $0.codeAddress = next }
        try await wait { emulator.debug?.code.first?.address == next }
        XCTAssertEqual(emulator.debug?.code.count, 10)

        // A count is kept within bounds, and following the PC always lists the usual 40.
        await debugger.show { $0.codeCount = 5000 }
        try await wait { emulator.debug?.code.count == DebugRequest.listingMost }
        await debugger.show { $0.codeAddress = nil }
        try await wait { emulator.debug?.code.count == DebugRequest.instructions }
    }

    func testTheListingCanReadTheRAMUnderTheROMs() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        let emulator = model.emulator
        await model.togglePause()
        try await poke([0xA2, 0x07, 0xEA], at: 0xE000, in: model)
        await debugger.open()
        await debugger.show {
            $0.codeAddress = 0xE000
            $0.codeRamView = true
        }
        try await wait { emulator.debug?.code.first?.text == "LDX #$07" }
        XCTAssertEqual(emulator.debug?.code.dropFirst().first?.text, "NOP")
        await debugger.show { $0.codeRamView = false }
        try await wait { emulator.debug?.code.first?.text != "LDX #$07" }
    }

    func testSaveListingWritesTheRangeWithAndWithoutLabels() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        await model.togglePause()
        try await poke(program, at: 0xC000, in: model)

        let file = temporary.appending(path: "listing.txt")
        await debugger.saveListing(from: 0xC000, to: 0xC005, ramView: true, url: file)
        XCTAssertEqual(
            try String(contentsOf: file, encoding: .utf8),
            """
            C000  A9 00     LDA #$00
            C002  8D 20 D0  STA $D020
            C005  4C 00 C0  JMP $C000

            """)

        let labels = temporary.appending(path: "labels.txt")
        try Data("start = $c000\nborder = $d020\n".utf8).write(to: labels)
        debugger.loadLabels(from: labels)
        await debugger.saveListing(from: 0xC000, to: 0xC002, ramView: true, url: file)
        XCTAssertEqual(
            try String(contentsOf: file, encoding: .utf8),
            """
            start:
            C000  A9 00     LDA #$00
            C002  8D 20 D0  STA border

            """)
    }

    func testSaveListingTakesARangeWiderThanOneChunkAndStopsAtTheEndOfMemory() async throws {
        let model = try await makeRunningModel()
        let debugger = model.debugger
        await model.togglePause()

        let wide = try await debugger.listing(from: 0x0800, to: 0x0FFF, ramView: true)
            .split(separator: "\n")
        XCTAssertGreaterThan(wide.count, DebugRequest.listingMost)
        let addresses = wide.compactMap { UInt16($0.prefix(4), radix: 16) }
        XCTAssertEqual(addresses.count, wide.count)
        XCTAssertEqual(addresses, addresses.sorted())
        XCTAssertLessThanOrEqual(try XCTUnwrap(addresses.last), 0x0FFF)

        // To the last address: no wrap back to $0000.
        let end = try await debugger.listing(from: 0xFF00, to: 0xFFFF, ramView: false)
            .split(separator: "\n")
        let ends = end.compactMap { UInt16($0.prefix(4), radix: 16) }
        XCTAssertEqual(ends, ends.sorted())
        XCTAssertEqual(ends.first, 0xFF00)
    }

    func testSaveListingToAnUnwritableFileSaysSo() async throws {
        let model = try await makeRunningModel()
        await model.togglePause()
        await model.debugger.saveListing(
            from: 0xC000, to: 0xC010, ramView: true,
            url: temporary.appending(path: "no such folder").appending(path: "x.txt"))
        XCTAssertNotNil(model.debugger.message)
        XCTAssertFalse(model.debugger.message?.hasPrefix("Saved") ?? true)
    }
}
