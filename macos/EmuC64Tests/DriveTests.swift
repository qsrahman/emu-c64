import XCTest

@testable import EmuC64

/// The disk drive in the app: the setting, the disk in it and the machine that has it. The drive's
/// ROM here is synthetic, so these show the wiring; DOS itself is tried by the core's tests.
@MainActor
final class DriveTests: TemporaryDirectoryTestCase {
    private var data: URL { temporary.appending(path: "emu-c64") }

    private func makeModel(driveROM: Bool = true) throws -> AppModel {
        let roms = data.appending(path: "roms")
        for role in FirmwareRole.allCases where role.isRequired || driveROM {
            let url = roms.appending(path: role.defaultRelativePath)
            try FileManager.default.createDirectory(
                at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            try SyntheticFirmware.bytes(for: role).write(to: url)
        }
        return AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
    }

    private func disk(named name: String) throws -> URL {
        let url = temporary.appending(path: name)
        try BlankDisk.make(name: name).write(to: url)
        return url
    }

    private func waitFor(
        _ model: AppModel, timeout: Double = 3, _ condition: (MachineStatus) -> Bool
    ) async throws {
        for _ in 0..<Int(timeout * 100) where !condition(model.emulator.status) {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertTrue(condition(model.emulator.status), "\(model.emulator.status)")
    }

    func testTheDriveIsOffUnlessAsked() async throws {
        let model = try makeModel()
        XCTAssertFalse(model.driveEnabled)
        XCTAssertTrue(model.driveROMUsable)
        await model.powerOn()
        try await waitFor(model) { $0.powered }
        XCTAssertFalse(model.emulator.status.drive.attached)
        model.emulator.shutdown()
    }

    func testPowerOnWithTheDriveConnectsIt() async throws {
        let model = try makeModel()
        model.setDriveEnabled(true)
        await model.powerOn()
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.drive.attached }
        XCTAssertFalse(model.emulator.status.drive.hasDisk)
        // The setting is kept.
        XCTAssertTrue(try makeModelReading().driveEnabled)
        model.emulator.shutdown()
    }

    func testTheDriveMotorWarpsUnlessTurnedOff() async throws {
        let model = try makeModel()
        // A drive ROM that only turns the motor on: VIA 2's port B bit 2.
        var rom = [UInt8](repeating: 0, count: 0x4000)
        let code: [UInt8] = [0xA9, 0x04, 0x8D, 0x02, 0x1C, 0x8D, 0x00, 0x1C, 0x4C, 0x08, 0xC0]
        rom.replaceSubrange(0..<code.count, with: code)
        rom.replaceSubrange(0x3FFC..<0x3FFE, with: [0x00, 0xC0])
        try Data(rom).write(
            to: data.appending(path: "roms")
                .appending(path: FirmwareRole.drive1541.defaultRelativePath))
        model.setDriveEnabled(true)
        XCTAssertTrue(model.warpsOnDriveMotor)

        await model.powerOn()
        try await waitFor(model) { $0.motorWarp }
        // The user's own warp is another matter.
        XCTAssertFalse(model.emulator.status.warp)

        model.setWarpsOnDriveMotor(false)
        try await waitFor(model) { !$0.motorWarp }
        XCTAssertFalse(try makeModelReading().warpsOnDriveMotor)
        model.emulator.shutdown()
    }

    private func makeModelReading() throws -> AppModel {
        AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
    }

    func testADiskGoesInAndOutAndCanBeProtected() async throws {
        let model = try makeModel()
        model.setDriveEnabled(true)
        await model.powerOn()
        let url = try disk(named: "A.d64")

        await model.insertDisk(url)
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.drive.hasDisk }
        XCTAssertEqual(model.diskURL, url)
        XCTAssertFalse(model.emulator.status.drive.writeProtected)

        await model.setDiskWriteProtected(true)
        try await waitFor(model) { $0.drive.writeProtected }
        XCTAssertTrue(model.diskIsWriteProtected)

        await model.ejectDisk()
        try await waitFor(model) { !$0.drive.hasDisk }
        XCTAssertNil(model.diskURL)
        model.emulator.shutdown()
    }

    func testInsertingADiskWithTheMachineOffStartsItWithADrive() async throws {
        let model = try makeModel()
        await model.insertDisk(try disk(named: "A.d64"))
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.powered && $0.drive.attached && $0.drive.hasDisk }
        XCTAssertTrue(model.driveEnabled)
        model.emulator.shutdown()
    }

    func testWithoutTheROMThereIsNoDriveAndTheUserIsTold() async throws {
        let model = try makeModel(driveROM: false)
        XCTAssertFalse(model.driveROMUsable)
        await model.insertDisk(try disk(named: "A.d64"))
        XCTAssertTrue(model.actionError?.contains("1541") == true, "\(model.actionError ?? "")")
        XCTAssertNil(model.diskURL)
        XCTAssertFalse(model.emulator.status.powered)
        model.emulator.shutdown()
    }

    func testAMachineStartedWithoutADriveDoesNotGainOne() async throws {
        let model = try makeModel()
        await model.powerOn()
        try await waitFor(model) { $0.powered }
        await model.insertDisk(try disk(named: "A.d64"))
        XCTAssertTrue(model.actionError?.contains("no disk drive") == true, "\(model.actionError ?? "")")
        XCTAssertNil(model.diskURL)
        model.emulator.shutdown()
    }

    func testTheDiskStaysInTheDriveWhenThePowerIsCycled() async throws {
        let model = try makeModel()
        await model.insertDisk(try disk(named: "A.d64"))
        try await waitFor(model) { $0.drive.hasDisk }
        await model.powerCycle()
        try await waitFor(model) { $0.powered && $0.drive.hasDisk }
        model.emulator.shutdown()
    }

    func testNextDiskGoesThroughTheDisksChosenTogether() async throws {
        let model = try makeModel()
        let first = try disk(named: "A.d64")
        let second = try disk(named: "B.d64")
        await model.insertDisks([first, second])
        XCTAssertEqual(model.diskURL, first)
        await model.nextDisk(offset: 1)
        XCTAssertEqual(model.diskURL, second)
        await model.nextDisk(offset: 1)
        XCTAssertEqual(model.diskURL, first)
        await model.nextDisk(offset: -1)
        XCTAssertEqual(model.diskURL, second)
        model.emulator.shutdown()
    }

    func testAFileThatIsNotADiskIsRefusedAndTheOldDiskStays() async throws {
        let model = try makeModel()
        let good = try disk(named: "A.d64")
        await model.insertDisk(good)
        let bad = temporary.appending(path: "bad.d64")
        try Data(count: 1000).write(to: bad)
        await model.insertDisk(bad)
        XCTAssertNotNil(model.programNotice)
        XCTAssertEqual(model.diskURL, good)
        try await waitFor(model) { $0.drive.hasDisk }
        model.emulator.shutdown()
    }

    func testANewBlankDiskIsNamedForItsFileAndPutInTheDrive() async throws {
        let model = try makeModel()
        let url = temporary.appending(path: "My Games.d64")
        await model.newBlankDisk(at: url)
        XCTAssertNil(model.actionError)
        let image = try Data(contentsOf: url)
        XCTAssertEqual(image.count, 174848)
        let disk = try Disk(image)
        XCTAssertTrue(disk.title.contains("MY GAMES"), disk.title)
        try await waitFor(model) { $0.drive.hasDisk }
        model.emulator.shutdown()
    }

    func testAStateKeepsTheDriveAndItsDiskButNotTheFile() async throws {
        let model = try makeModel()
        await model.insertDisk(try disk(named: "A.d64"))
        try await waitFor(model) { $0.drive.hasDisk }
        await model.saveState()
        XCTAssertNil(model.actionError)
        await model.ejectDisk()
        try await waitFor(model) { !$0.drive.hasDisk }

        await model.loadState()
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.drive.attached && $0.drive.hasDisk }
        XCTAssertNil(model.diskURL)
        model.emulator.shutdown()
    }

    func testOpeningADiskWithTheDriveOnPutsItInTheDrive() async throws {
        let model = try makeModel()
        model.setDriveEnabled(true)
        let url = try disk(named: "A.d64")
        await model.openFile(url)
        XCTAssertNil(model.actionError)
        try await waitFor(model) { $0.powered && $0.drive.hasDisk }
        XCTAssertEqual(model.diskURL, url)
        // Still there to browse.
        XCTAssertEqual(model.mediaURL, url)
        model.emulator.shutdown()
    }

    func testOpeningADiskWithTheDriveOffOnlyMountsIt() async throws {
        let model = try makeModel()
        let url = try disk(named: "A.d64")
        await model.openFile(url)
        XCTAssertEqual(model.mediaURL, url)
        XCTAssertNil(model.diskURL)
        XCTAssertFalse(model.emulator.status.powered)
        model.emulator.shutdown()
    }

    func testLoadingTheFirstProgramNeedsADiskInTheDrive() async throws {
        let model = try makeModel()
        model.setDriveEnabled(true)
        await model.powerOn()
        try await waitFor(model) { $0.powered && $0.drive.attached }
        model.loadFirstProgram()  // no disk: does nothing, and does not fail
        XCTAssertNil(model.actionError)
        model.emulator.shutdown()
    }

    func testTheDisksAreRememberedAndPutBackAtPowerOn() async throws {
        let model = try makeModel()
        let first = try disk(named: "A.d64")
        let second = try disk(named: "B.d64")
        await model.insertDisks([first, second])
        await model.nextDisk(offset: 1)
        try await waitFor(model) { $0.drive.hasDisk }
        model.emulator.shutdown()

        let again = try makeModelReading()
        XCTAssertEqual(again.diskList, [first, second])
        XCTAssertEqual(again.diskURL, second)
        await again.powerOn()
        try await waitFor(again) { $0.powered && $0.drive.hasDisk }
        // Eject is remembered too, and the list stays.
        await again.ejectDisk()
        again.emulator.shutdown()
        let last = try makeModelReading()
        XCTAssertNil(last.diskURL)
        XCTAssertEqual(last.diskList, [first, second])
        last.emulator.shutdown()
    }

    func testADiskWhoseFileIsGoneIsForgotten() async throws {
        let model = try makeModel()
        let kept = try disk(named: "A.d64")
        let gone = try disk(named: "B.d64")
        await model.insertDisks([kept, gone])
        model.emulator.shutdown()
        try FileManager.default.removeItem(at: gone)

        let again = try makeModelReading()
        XCTAssertEqual(again.diskList, [kept])
        XCTAssertEqual(again.diskURL, kept)
        again.emulator.shutdown()
    }

    func testTheDiskListKeepsTheNewestAndCanBeCleared() async throws {
        let model = try makeModel()
        let urls = try (0..<(AppModel.diskListLimit + 3)).map { try disk(named: "D\($0).d64") }
        for url in urls { await model.insertDisk(url) }
        XCTAssertEqual(model.diskList, Array(urls.suffix(AppModel.diskListLimit)))
        XCTAssertEqual(model.diskURL, urls.last)

        model.clearDiskList()
        XCTAssertEqual(model.diskList, [urls.last])
        let again = try makeModelReading()
        XCTAssertEqual(again.diskList, [urls.last])
        again.emulator.shutdown()
        model.emulator.shutdown()
    }

    func testABlankDiskIsAnEmptyD64() throws {
        let image = try BlankDisk.make(name: "TEST", id: "AB")
        XCTAssertEqual(image.count, 174848)
        let disk = try Disk(image)
        XCTAssertTrue(disk.files.isEmpty)
        XCTAssertThrowsError(try BlankDisk.make(name: "X", id: "A"))
    }

    /// The real ROMs, copied from the directory named by EMU_C64_TEST_ROMS, which is laid out as
    /// the app's own; the tests that need them are skipped without it.
    private func realModel() throws -> AppModel {
        guard let source = ProcessInfo.processInfo.environment["EMU_C64_TEST_ROMS"] else {
            throw XCTSkip("EMU_C64_TEST_ROMS is not set")
        }
        let roms = data.appending(path: "roms")
        for role in FirmwareRole.allCases {
            let url = roms.appending(path: role.defaultRelativePath)
            try FileManager.default.createDirectory(
                at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            try FileManager.default.copyItem(
                at: URL(filePath: source).appending(path: role.defaultRelativePath), to: url)
        }
        return AppModel(environment: [:], applicationSupport: temporary, playsAudio: false)
    }

    /// With the real ROMs, DOS writes to the disk, and the app puts what it wrote in the D64 file.
    func testWhatDOSWritesIsSavedToTheFile() async throws {
        let model = try realModel()
        let url = try disk(named: "WRITE.d64")
        await model.insertDisk(url)
        XCTAssertNil(model.actionError)
        await model.toggleWarp()
        try await Task.sleep(for: .seconds(1))
        model.type("10 PRINT 1\nSAVE\"HI\",8\n")

        // DOS writes, then stops the motor, and the app saves the file when it has.
        try await waitFor(model, timeout: 60) { $0.drive.modified }
        try await waitFor(model, timeout: 60) { !$0.drive.modified && !$0.drive.motor }
        let saved = try Disk(Data(contentsOf: url))
        XCTAssertEqual(saved.files.map(\.name), ["HI"])
        XCTAssertNil(model.emulator.status.diskError)
        model.emulator.shutdown()
    }

    /// The Media window lists the file as it was opened; after the drive has written to it the
    /// listing is read again.
    func testTheMediaListingShowsWhatTheDriveWrote() async throws {
        let model = try realModel()
        model.setDriveEnabled(true)
        let url = try disk(named: "LIST.d64")
        await model.openFile(url)
        XCTAssertEqual(model.mediaURL, url)
        XCTAssertEqual(model.media?.files.count, 0)
        await model.toggleWarp()
        try await Task.sleep(for: .seconds(1))
        model.type("10 PRINT 1\nSAVE\"HI\",8\n")
        try await waitFor(model, timeout: 60) { $0.drive.modified }
        try await waitFor(model, timeout: 60) { !$0.drive.modified && !$0.drive.motor }

        model.reloadMediaFromDrive()
        XCTAssertEqual(model.media?.files.map(\.name), ["HI"])
        model.emulator.shutdown()
    }

    /// If the D64's folder cannot be written the user is told, and the disk stays in the drive
    /// with its changes instead of the app trying again on every status.
    func testAFileThatCannotBeWrittenIsReported() async throws {
        let model = try realModel()
        let folder = temporary.appending(path: "locked")
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let url = folder.appending(path: "LOCKED.d64")
        try BlankDisk.make(name: "LOCKED").write(to: url)
        await model.insertDisk(url)
        XCTAssertNil(model.actionError)
        // An atomic write makes a new file beside the old one, so the folder is what to lock.
        try FileManager.default.setAttributes([.posixPermissions: 0o555], ofItemAtPath: folder.path)
        addTeardownBlock {
            try? FileManager.default.setAttributes(
                [.posixPermissions: 0o755], ofItemAtPath: folder.path)
        }
        await model.toggleWarp()
        try await Task.sleep(for: .seconds(1))
        model.type("10 PRINT 1\nSAVE\"HI\",8\n")

        try await waitFor(model, timeout: 60) { $0.diskError != nil }
        XCTAssertTrue(
            model.emulator.status.diskError?.contains("LOCKED.d64") == true,
            "\(model.emulator.status.diskError ?? "")")
        // The disk is still in the drive, with what was written to it.
        try await waitFor(model, timeout: 60) { $0.drive.hasDisk && $0.drive.modified }
        model.emulator.shutdown()
    }
}
