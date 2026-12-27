import XCTest

@testable import EmuC64

@MainActor
final class AppModelTests: TemporaryDirectoryTestCase {
    private var data: URL { temporary.appending(path: "emu-c64") }

    private func makeModel() -> AppModel {
        AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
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

    private func makeModel(_ arguments: [String]) -> AppModel {
        AppModel(
            environment: [:], applicationSupport: temporary, playsAudio: false,
            launch: LaunchArguments.parse(arguments, workingDirectory: temporary))
    }

    private func savedMachine() throws -> [String: Any] {
        let bytes = try Data(contentsOf: data.appending(path: "config.json"))
        let object = try JSONSerialization.jsonObject(with: bytes) as? [String: Any]
        return try XCTUnwrap(object?["machine"] as? [String: Any])
    }

    func testLaunchArgumentsApplyToThisRunOnly() throws {
        // The file says NTSC and the 6581.
        let first = makeModel()
        first.setMachineModel(MachineModel(isNTSC: true, is8580: false))
        first.emulator.shutdown()

        let model = makeModel(["--pal", "--sid-model", "8580", "--drive", "--mute"])
        XCTAssertEqual(model.machineModel, MachineModel(isNTSC: false, is8580: true))
        XCTAssertTrue(model.driveEnabled)
        XCTAssertTrue(model.audioSettings.muted)

        // Saving another part of a section must not carry the overrides into the file.
        model.setDriveEnabled(false)
        var machine = try savedMachine()
        XCTAssertEqual(machine["video_standard"] as? String, "NTSC")
        XCTAssertEqual(machine["sid_model"] as? String, "6581")
        XCTAssertEqual(machine["drive"] as? Bool, false)
        var louder = model.audioSettings
        louder.volume = 0.5
        model.setAudioSettings(louder)
        let saved = try Data(contentsOf: data.appending(path: "config.json"))
        let audio = try XCTUnwrap(
            (try JSONSerialization.jsonObject(with: saved) as? [String: Any])?["audio"]
                as? [String: Any])
        XCTAssertEqual(audio["volume"] as? Double, 0.5)
        XCTAssertNotEqual(audio["muted"] as? Bool, true)

        // What the user changes is theirs from then on: the standard, not the SID model.
        model.setMachineModel(MachineModel(isNTSC: true, is8580: true))
        machine = try savedMachine()
        XCTAssertEqual(machine["video_standard"] as? String, "NTSC")
        XCTAssertEqual(machine["sid_model"] as? String, "6581")
        model.setMachineModel(MachineModel(isNTSC: false, is8580: true))
        machine = try savedMachine()
        XCTAssertEqual(machine["video_standard"] as? String, "PAL")
        model.emulator.shutdown()

        // The next launch, without arguments, finds what the file says.
        let next = makeModel()
        XCTAssertEqual(next.machineModel, MachineModel(isNTSC: false, is8580: false))
        XCTAssertFalse(next.audioSettings.muted)
        next.emulator.shutdown()
    }

    func testLabelsFromTheLaunchAreForThisRunOnly() async throws {
        let remembered = temporary.appending(path: "kept.lbl")
        try Data("kept = $c000\n".utf8).write(to: remembered)
        let mine = temporary.appending(path: "main.lbl")
        try Data("al 00C100 .start\n".utf8).write(to: mine)
        let first = makeModel()
        first.debugger.loadLabels(from: remembered)
        first.emulator.shutdown()

        let model = makeModel(["--labels", mine.path])
        XCTAssertEqual(model.debugger.labels, [0xC000: "kept"])
        await model.performStartup()
        XCTAssertEqual(model.debugger.labels, [0xC100: "start"])
        XCTAssertNil(model.programNotice)
        // Saving the debugger's other settings keeps the file that was remembered.
        model.debugger.toggleBreakpoint(0xC100)
        model.emulator.shutdown()

        let next = makeModel()
        XCTAssertEqual(next.debugger.labels, [0xC000: "kept"])
        XCTAssertEqual(next.emulator.breakpoints, [0xC100])
        next.emulator.shutdown()
    }

    func testALabelFileThatCannotBeReadIsReported() async {
        let model = makeModel(["--labels", temporary.appending(path: "gone.lbl").path])
        await model.performStartup()
        XCTAssertTrue(model.programNotice?.contains("gone.lbl") == true, "\(model.programNotice ?? "")")
        model.emulator.shutdown()
    }

    func testAMistakeInTheArgumentsIsReportedAndNothingIsApplied() async throws {
        try writeROMs(under: data.appending(path: "roms"))
        let program = try writeProgram("basic.prg", [0x01, 0x08, 0x00, 0x00])
        let model = makeModel(["--ntsc", "--bogus", program.path])
        XCTAssertEqual(model.launchProblems, ["Unknown option --bogus."])
        XCTAssertEqual(model.machineModel, MachineModel())
        await model.performStartup()
        XCTAssertFalse(model.emulator.mode.powered)
        model.dismissLaunchProblems()
        XCTAssertEqual(model.launchProblems, [])
        model.emulator.shutdown()
    }

    func testStartupOpensTheFileOnce() async throws {
        try writeROMs(under: data.appending(path: "roms"))
        let program = try writeProgram("basic.prg", [0x01, 0x08, 0x00, 0x00])
        let model = makeModel(["--ntsc", program.path])
        XCTAssertEqual(model.launchProblems, [])
        XCTAssertFalse(model.emulator.mode.powered)

        await model.performStartup()
        try await waitFor(model) { $0.powered }
        XCTAssertNil(model.programNotice)
        XCTAssertEqual(model.recentPrograms.map(\.lastPathComponent), ["basic.prg"])
        XCTAssertTrue(model.emulator.status.powered)

        // A second call does nothing.
        await model.powerOff()
        await model.performStartup()
        XCTAssertFalse(model.emulator.mode.powered)
        model.emulator.shutdown()
    }

    func testStartsWithoutFirmwareAndSaysWhatIsMissing() async {
        let model = makeModel()
        XCTAssertEqual(model.diagnostics, [])
        XCTAssertEqual(model.firmware.map(\.status), Array(repeating: .missing, count: 4))

        model.showingSetup = false
        await model.powerOn()
        let error = model.actionError ?? ""
        for name in ["BASIC", "KERNAL", "Character generator"] {
            XCTAssertTrue(error.contains(name), error)
        }
        XCTAssertFalse(error.contains("1541"), error)
        // No paths: the setup sheet, which opens, shows where the files go.
        XCTAssertFalse(error.contains("/"), error)
        XCTAssertTrue(model.showingSetup)
        model.emulator.shutdown()
    }

    func testPowerPauseResetAndOff() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        await model.powerOn()
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.powered && $0.cycles > 50_000 }
        XCTAssertEqual(model.emulator.status.pc & 0xFF00, 0xE000)

        // Menus read `mode`, which a running machine must leave alone.
        XCTAssertEqual(model.emulator.mode, MachineMode(powered: true))
        let changed = expectation(description: "the menus' state changed")
        changed.isInverted = true
        withObservationTracking {
            _ = model.emulator.mode
        } onChange: {
            changed.fulfill()
        }
        let started = model.emulator.status.cycles
        await fulfillment(of: [changed], timeout: 0.4)
        // Not asserted at once: under a sanitizer one slice of emulation can outlast the wait.
        try await waitFor(model) { $0.cycles > started }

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

    func testDroppedFilesAreUsedInPlace() async throws {
        var bytes = SyntheticFirmware.bytes(for: .basic)
        bytes.replaceSubrange(4..<12, with: Data("CBMBASIC".utf8))
        let basic = temporary.appending(path: "a.bin")
        let junk = temporary.appending(path: "junk.bin")
        try bytes.write(to: basic)
        try Data(count: 3).write(to: junk)

        let model = makeModel()
        XCTAssertTrue(model.showingSetup)
        XCTAssertEqual(model.useFirmwareFiles([basic, junk]), ["junk.bin"])
        XCTAssertEqual(model.firmware.first { $0.role == .basic }?.url.path, basic.path)
        XCTAssertEqual(model.missingFirmware.map(\.role), [.kernal, .chargen])
        model.emulator.shutdown()
    }

    func testSettingsAreSavedAndReloaded() async throws {
        let model = makeModel()
        var settings = model.settings
        settings.palette = .colodore
        settings.border = .full
        settings.effect = .crt
        model.setSettings(settings)
        model.setMachineModel(MachineModel(isNTSC: true, is8580: true))
        XCTAssertNil(model.actionError)
        model.emulator.shutdown()

        let again = makeModel()
        XCTAssertEqual(again.settings, settings)
        XCTAssertEqual(again.machineModel, MachineModel(isNTSC: true, is8580: true))
        XCTAssertNil(again.diagnostics.first)
        again.emulator.shutdown()
    }

    func testWarpKeepsRunningAndPowerCycleRestarts() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        await model.powerOn()
        await model.toggleWarp()
        // No speed is asserted: an instrumented debug build may not reach real time.
        let start = model.emulator.status.cycles
        try await waitFor(model) { $0.warp && $0.cycles > start + 100_000 }
        await model.toggleWarp()
        try await waitFor(model) { !$0.warp }
        let cycles = model.emulator.status.cycles
        await model.powerCycle()
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.powered && $0.cycles < cycles }
        model.saveScreenshot()
        XCTAssertNil(model.actionError)
        XCTAssertNotNil(model.lastScreenshot)
        model.emulator.shutdown()
    }

    func testSpeedSettingPacesTheMachineAndIsKept() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        XCTAssertEqual(model.speedPercent, 100)
        model.setSpeedPercent(50)
        await model.powerOn()
        // Only the ceiling is asserted: an instrumented build may not reach even half speed.
        try await waitFor(model) { $0.speed > 0 && $0.speed <= 70 }

        let again = makeModel()
        XCTAssertEqual(again.speedPercent, 50)
        again.setSpeedPercent(37)
        XCTAssertEqual(again.speedPercent, 100)
        again.emulator.shutdown()
        model.emulator.shutdown()
    }

    private func writeProgram(_ name: String, _ bytes: [UInt8]) throws -> URL {
        let url = temporary.appending(path: name)
        try Data(bytes).write(to: url)
        return url
    }

    func testStartingALoadedProgramByJumping() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        // $C000: LDA #$42, STA $C100, RTS. Typing SYS is not tried: the synthetic firmware has no
        // keyboard routine to read it.
        let code = try writeProgram(
            "code.prg", [0x00, 0xC0, 0xA9, 0x42, 0x8D, 0x00, 0xC1, 0x60])
        await model.openFile(code)
        XCTAssertEqual(model.programStart, ProgramStart(address: 0xC000, jumps: false))
        let before = try await memory(model, at: 0xC100)
        XCTAssertEqual(before, 0)

        await model.startLoadedProgram(ProgramStart(address: 0xC000, jumps: true))
        try await waitUntil { try await self.memory(model, at: 0xC100) == 0x42 }
        model.emulator.shutdown()
    }

    private func memory(_ model: AppModel, at address: Int) async throws -> UInt8 {
        try await model.emulator.readMemory(ramView: true)[address]
    }

    private func waitUntil(_ condition: () async throws -> Bool) async throws {
        for _ in 0..<100 {
            if try await condition() { return }
            try await Task.sleep(for: .milliseconds(50))
        }
        XCTFail("Timed out")
    }

    func testOpeningProgramsRunsThemAndRemembersThem() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        let basic = try writeProgram("basic.prg", [0x01, 0x08, 0x00, 0x00])
        let code = try writeProgram("code.PRG", [0x00, 0xC0, 0x60])

        // Opening powers the machine on.
        await model.openFile(basic)
        XCTAssertNil(model.programNotice)
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.powered }

        await model.openFile(code)
        XCTAssertTrue(model.programNotice?.contains("$C000 (49152)") == true)
        XCTAssertEqual(model.programStart, ProgramStart(address: 0xC000, jumps: false))
        XCTAssertEqual(model.recentPrograms.map(\.lastPathComponent), ["code.PRG", "basic.prg"])

        await model.openFile(basic)
        XCTAssertEqual(model.recentPrograms.map(\.lastPathComponent), ["basic.prg", "code.PRG"])
        model.emulator.shutdown()

        let reopened = makeModel()
        XCTAssertEqual(reopened.recentPrograms.map(\.lastPathComponent), ["basic.prg", "code.PRG"])
        reopened.clearRecentPrograms()
        XCTAssertEqual(reopened.recentPrograms, [])
        reopened.emulator.shutdown()
    }

    func testOpeningADiskListsItAndRunsAProgramFromIt() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        let url = temporary.appending(path: "games.D64")
        try SyntheticDisk.image().write(to: url)

        await model.openFile(url)
        XCTAssertNil(model.programNotice)
        XCTAssertEqual(model.mediaMounts, 1)
        XCTAssertEqual(model.recentPrograms.map(\.lastPathComponent), ["games.D64"])
        let disk = try XCTUnwrap(model.media)
        XCTAssertEqual(disk.title, "\"TEST\" AB 2A")
        XCTAssertEqual(disk.summary, "34 blocks free")
        XCTAssertFalse(disk.isDamaged)
        XCTAssertEqual(disk.files.map(\.name), ["HELLO", "NOTES"])
        XCTAssertEqual(disk.files.map(\.typeText), ["PRG", "SEQ"])
        XCTAssertEqual(try disk.read(disk.files[0]), Data([0x01, 0x08, 0x00, 0x00]))

        await model.runMediaFile(disk.files[0])
        XCTAssertNil(model.programNotice)
        await model.runMediaFile(disk.files[1])
        XCTAssertTrue(model.programNotice?.contains("not a program") == true)

        // A bad image leaves the mounted disk alone.
        let bad = temporary.appending(path: "bad.d64")
        try Data(count: 100).write(to: bad)
        await model.openFile(bad)
        XCTAssertTrue(model.programNotice?.contains("bad.d64") == true)
        XCTAssertEqual(model.mediaURL, url)

        model.ejectMedia()
        XCTAssertNil(model.media)
        model.emulator.shutdown()
    }

    func testOpeningAP00RunsIt() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        var bytes = Array("C64File".utf8) + [UInt8](repeating: 0, count: 19)
        bytes += [0x00, 0xC0, 0x60]
        let url = try writeProgram("code.P00", bytes)

        await model.openFile(url)
        XCTAssertTrue(model.programNotice?.contains("$C000 (49152)") == true)
        XCTAssertEqual(model.recentPrograms.map(\.lastPathComponent), ["code.P00"])
        model.emulator.shutdown()
    }

    func testOpeningAT64ListsItAndRunsAFile() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        var bytes = Array("C64 tape image file".utf8) + [UInt8](repeating: 0, count: 13)
        bytes += [0, 1, 1, 0, 1, 0, 0, 0] + Array("ARCHIVE".utf8)
        bytes += [UInt8](repeating: 0x20, count: 64 - bytes.count)
        // One entry: a BASIC program of two bytes at $0801, its data at 96.
        bytes += [1, 0x82, 0x01, 0x08, 0x03, 0x08, 0, 0, 96, 0, 0, 0, 0, 0, 0, 0]
        bytes += Array("HELLO".utf8) + [UInt8](repeating: 0x20, count: 11)
        bytes += [0, 0]
        let url = try writeProgram("tape.t64", bytes)

        await model.openFile(url)
        XCTAssertNil(model.programNotice)
        let archive = try XCTUnwrap(model.media)
        XCTAssertEqual(archive.title, "\"ARCHIVE\"")
        XCTAssertEqual(archive.summary, "1 file")
        XCTAssertEqual(archive.files.map(\.name), ["HELLO"])
        XCTAssertEqual(try archive.read(archive.files[0]), Data([0x01, 0x08, 0x00, 0x00]))

        await model.runMediaFile(archive.files[0])
        XCTAssertNil(model.programNotice)
        XCTAssertNil(model.actionError)
        model.emulator.shutdown()
    }

    func testLoadingWithoutRunningAndRunningADisk() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        let url = temporary.appending(path: "games.d64")
        try SyntheticDisk.image().write(to: url)

        await model.openFile(url, mode: .load)
        XCTAssertEqual(model.mediaMounts, 1)
        XCTAssertFalse(model.emulator.status.powered)

        // Running starts the first program and leaves the Media window alone.
        await model.openFile(url, mode: .run)
        XCTAssertNil(model.programNotice)
        XCTAssertEqual(model.mediaMounts, 1)
        try await waitFor(model) { $0.powered }

        let code = try writeProgram("code.prg", [0x00, 0xC0, 0x60])
        await model.openFile(code, mode: .load)
        XCTAssertTrue(model.programNotice?.contains("$C000") == true)
        model.emulator.shutdown()
    }

    func testAProgramThatLoadsOverTheStackIsWarnedAbout() async throws {
        XCTAssertFalse(Program(address: 0x0801, length: 100, isBasic: true).overwritesStack)
        XCTAssertFalse(Program(address: 0x0002, length: 0xFE, isBasic: false).overwritesStack)
        XCTAssertFalse(Program(address: 0x0200, length: 100, isBasic: false).overwritesStack)
        XCTAssertTrue(Program(address: 0x0002, length: 0xFF, isBasic: false).overwritesStack)

        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        let url = try writeProgram("autostart.prg", [0x20, 0x01] + [UInt8](repeating: 0, count: 300))
        await model.openFile(url, mode: .run)
        XCTAssertTrue(model.programNotice?.contains("over the stack") == true)
        XCTAssertEqual(model.programStart, ProgramStart(address: 0x0120, jumps: true))
        model.emulator.shutdown()
    }

    func testSavingAProgramFromADiskWritesAPRG() async throws {
        let model = makeModel()
        let url = temporary.appending(path: "games.d64")
        try SyntheticDisk.image().write(to: url)
        await model.openFile(url, mode: .load)

        let file = try XCTUnwrap(model.media?.files.first { $0.kind == .prg })
        let saved = temporary.appending(path: "saved.prg")
        model.saveMediaFile(file, to: saved)
        XCTAssertNil(model.programNotice)
        XCTAssertEqual(try Data(contentsOf: saved), try model.media?.read(file))

        model.saveMediaFile(file, to: temporary.appending(path: "no such folder/saved.prg"))
        XCTAssertTrue(model.programNotice?.contains("could not be saved") == true)
        model.emulator.shutdown()
    }

    func testPausingInTheBackgroundResumesOnlyWhatItPaused() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        await model.powerOn()
        try await waitFor(model) { $0.powered }

        // Off by default.
        await model.setAppActive(false)
        XCTAssertFalse(model.emulator.mode.paused)

        model.setPausesInBackground(true)
        await model.setAppActive(false)
        try await waitFor(model) { $0.paused }
        await model.setAppActive(true)
        try await waitFor(model) { !$0.paused }

        // Paused by the user: coming back leaves it paused.
        await model.togglePause()
        try await waitFor(model) { $0.paused }
        await model.setAppActive(false)
        await model.setAppActive(true)
        XCTAssertTrue(model.emulator.mode.paused)
        model.emulator.shutdown()

        let again = makeModel()
        XCTAssertTrue(again.pausesInBackground)
        again.emulator.shutdown()
    }

    func testBadProgramsAreRefusedWithoutDisturbingTheMachine() async throws {
        let model = makeModel()
        try writeROMs(under: data.appending(path: "roms"))
        let short = try writeProgram("short.prg", [0x01, 0x08])
        let huge = try writeProgram("huge.prg", [UInt8](repeating: 0, count: 200_000))
        let other = try writeProgram("disk.d64", [0x01, 0x08, 0x00])

        for url in [short, huge, other, temporary.appending(path: "missing.prg")] {
            model.programNotice = nil
            await model.openFile(url)
            XCTAssertTrue(
                model.programNotice?.contains(url.lastPathComponent) == true,
                url.lastPathComponent)
        }
        XCTAssertFalse(model.emulator.status.powered)
        XCTAssertEqual(model.recentPrograms, [])
        model.emulator.shutdown()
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

    /// VoiceOver reads this as the display's value, and the window shows it as its subtitle.
    func testTheStatusSummaryNamesWhatTheMachineIsDoing() {
        let model = makeModel()
        XCTAssertEqual(model.summary(of: MachineStatus()), "Off")
        var status = MachineStatus(powered: true, speed: 100)
        XCTAssertEqual(model.summary(of: status), "Running, PAL, 100% speed")
        status.paused = true
        XCTAssertEqual(model.summary(of: status), "Paused, PAL, 100% speed")
        status.jammed = true
        status.warp = true
        status.catchUps = 2
        XCTAssertEqual(model.summary(of: status), "Halted, PAL, 100% speed, warp, fell behind 2 times")
        model.emulator.shutdown()
    }
}
