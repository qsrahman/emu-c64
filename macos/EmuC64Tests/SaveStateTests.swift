import XCTest

@testable import EmuC64

@MainActor
final class SaveStateTests: TemporaryDirectoryTestCase {
    private var data: URL { temporary.appending(path: "emu-c64") }
    private var states: URL { data.appending(path: "states") }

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
        try await waitFor(model) { $0.powered && $0.cycles > 50_000 }
        return model
    }

    /// The status arrives on the main queue after the command returns. The wait ends as soon as the
    /// condition holds; the limit is generous because a sanitizer runs the machine at under a third
    /// of its speed.
    private func waitFor(
        _ model: AppModel, seconds: Double = 2, _ condition: (MachineStatus) -> Bool
    ) async throws {
        for _ in 0..<Int(seconds * 100) where !condition(model.emulator.status) {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertTrue(condition(model.emulator.status), "\(model.emulator.status)")
    }

    func testQuickLoadReturnsToTheMomentOfTheQuickSave() async throws {
        let model = try await makeRunningModel()
        await model.togglePause()
        let saved = model.emulator.status.cycles
        await model.saveState()
        XCTAssertNil(model.actionError)
        XCTAssertEqual(model.stateNotice, "Saved to Quick Save")
        XCTAssertEqual(model.stateEntries[.quick]?.info?.cycles, saved)
        XCTAssertTrue(
            FileManager.default.fileExists(atPath: states.appending(path: "quick.c64state").path))

        await model.togglePause()
        try await waitFor(model) { $0.cycles > saved + 400_000 }
        await model.loadState()
        XCTAssertNil(model.actionError)
        XCTAssertEqual(model.stateNotice, "Loaded Quick Save")
        XCTAssertLessThan(model.emulator.status.cycles, saved + 100_000)
        XCTAssertGreaterThanOrEqual(model.emulator.status.cycles, saved)
        // Running on from there.
        let loaded = model.emulator.status.cycles
        try await waitFor(model) { $0.cycles > loaded + 20_000 }
        model.emulator.shutdown()
    }

    func testASlotStateIsKeptAcrossLaunchesAndCanBeDeleted() async throws {
        let model = try await makeRunningModel()
        let slot = StateSlot.numbered[2]
        await model.saveState(to: slot)
        XCTAssertNotNil(model.stateEntries[slot])
        model.emulator.shutdown()

        let again = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        XCTAssertNotNil(again.stateEntries[slot]?.info)
        XCTAssertNil(again.stateEntries[.quick])
        again.deleteState(in: slot)
        XCTAssertNil(again.stateEntries[slot])
        XCTAssertNil(again.actionError)
        again.emulator.shutdown()
    }

    func testAStateThatCannotBeLoadedLeavesTheMachineRunning() async throws {
        let model = try await makeRunningModel()
        let empty = StateSlot.numbered[0]
        await model.loadState(from: empty)
        XCTAssertEqual(model.actionError, "Slot 1 is empty")

        let damaged = StateSlot.numbered[1]
        await model.saveState(to: damaged)
        let url = states.appending(path: "slot-2.c64state")
        var bytes = try Data(contentsOf: url)
        bytes[bytes.count / 2] ^= 0xFF
        try bytes.write(to: url)
        model.refreshStates()
        await model.loadState(from: damaged)
        XCTAssertTrue(
            model.actionError?.hasPrefix("Could not load Slot 2:") == true,
            model.actionError ?? "no error")

        try bytes.prefix(10).write(to: states.appending(path: "slot-3.c64state"))
        model.refreshStates()
        XCTAssertNil(model.stateEntries[StateSlot.numbered[2]]?.info)
        XCTAssertNotNil(model.stateEntries[StateSlot.numbered[2]]?.problem)

        let cycles = model.emulator.status.cycles
        try await waitFor(model) { $0.powered && $0.cycles > cycles + 20_000 }
        model.emulator.shutdown()
    }

    func testAStateCarriesItsOwnMachineModel() async throws {
        let model = try await makeRunningModel()
        await model.saveState()
        model.setMachineModel(MachineModel(isNTSC: true, is8580: true))
        await model.loadState()
        XCTAssertNil(model.actionError)
        XCTAssertEqual(model.stateEntries[.quick]?.info?.model, MachineModel())
        // The setting for the next power on is not the state's business.
        XCTAssertTrue(model.machineModel.isNTSC)
        model.emulator.shutdown()
    }

    func testSavingWithTheMachineOffDoesNothing() async throws {
        let model = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        await model.saveState()
        XCTAssertTrue(model.stateEntries.isEmpty)
        model.emulator.shutdown()
    }

    func testRewindGoesBackSeconds() async throws {
        let model = try await makeRunningModel()
        await model.rewind()
        XCTAssertNotNil(model.actionError, "right at power on there is nothing to go back to")

        let clock: UInt64 = 985_248
        try await waitFor(model, seconds: 40) { $0.cycles > 3 * clock + clock / 2 }
        let before = model.emulator.status.cycles
        await model.rewind()
        XCTAssertNil(model.actionError)
        XCTAssertLessThan(model.emulator.status.cycles + clock, before)
        // The machine goes on from there.
        let after = model.emulator.status.cycles
        try await waitFor(model) { $0.cycles > after + 20_000 }
        model.emulator.shutdown()
    }

    func testRewindCanBeTurnedOffAndTheChoiceIsKept() async throws {
        let model = try await makeRunningModel()
        XCTAssertEqual(model.rewindSeconds, 10)
        model.setRewindSeconds(0)
        XCTAssertEqual(model.rewindSeconds, 0)
        model.setPausesInBackground(true)
        XCTAssertEqual(model.rewindSeconds, 0, "another setting must not undo it")

        // Nothing is kept while it is off, however long the machine runs.
        let clock: UInt64 = 985_248
        try await waitFor(model, seconds: 40) { $0.cycles > 3 * clock }
        await model.rewind()
        XCTAssertNotNil(model.actionError)
        model.emulator.shutdown()

        let again = AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
        XCTAssertEqual(again.rewindSeconds, 0)
        XCTAssertTrue(again.pausesInBackground)
        again.emulator.shutdown()
    }

    func testStatesCanBeExportedImportedAndOpenedAsFiles() async throws {
        let model = try await makeRunningModel()
        await model.saveState()
        let file = temporary.appending(path: "copy.c64state")
        model.exportState(from: .quick, to: file)
        XCTAssertNil(model.actionError)
        XCTAssertEqual(try Data(contentsOf: file), try Data(contentsOf: states.appending(path: "quick.c64state")))

        let other = StateSlot.numbered[4]
        model.importState(from: file, to: other)
        XCTAssertNil(model.actionError)
        XCTAssertEqual(model.stateEntries[other]?.info?.cycles, model.stateEntries[.quick]?.info?.cycles)

        // Not a state: refused, and nothing lands in the slot.
        let junk = temporary.appending(path: "junk.c64state")
        try Data("not a state".utf8).write(to: junk)
        let empty = StateSlot.numbered[5]
        model.importState(from: junk, to: empty)
        XCTAssertNotNil(model.actionError)
        XCTAssertNil(model.stateEntries[empty])

        // Opened like any other file.
        await model.openFile(file)
        XCTAssertNil(model.actionError)
        XCTAssertEqual(model.stateNotice, "Loaded copy.c64state")
        let cycles = model.emulator.status.cycles
        try await waitFor(model) { $0.cycles > cycles + 20_000 }
        model.emulator.shutdown()
    }

    func testTheCurrentSlotCyclesAndWraps() async throws {
        let model = try await makeRunningModel()
        XCTAssertEqual(model.currentSlot, StateSlot.numbered[0])
        model.selectSlot(offset: -1)
        XCTAssertEqual(model.currentSlot, StateSlot.numbered[7])
        XCTAssertEqual(model.stateNotice, "Slot 8 selected")
        model.selectSlot(offset: 1)
        model.selectSlot(offset: 1)
        XCTAssertEqual(model.currentSlot, StateSlot.numbered[1])
        await model.saveState(to: model.currentSlot)
        XCTAssertNotNil(model.stateEntries[StateSlot.numbered[1]])
        model.emulator.shutdown()
    }
}
