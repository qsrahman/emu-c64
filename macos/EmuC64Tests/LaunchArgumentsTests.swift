import XCTest

@testable import EmuC64

final class LaunchArgumentsTests: XCTestCase {
    private let cwd = URL(filePath: "/work/dir", directoryHint: .isDirectory)

    private func parse(_ arguments: [String]) -> LaunchRequest {
        LaunchArguments.parse(arguments, workingDirectory: cwd)
    }

    private func problems(_ arguments: [String]) -> [String] { parse(arguments).problems }

    func testNoArgumentsIsAnEmptyRequest() {
        XCTAssertEqual(parse([]), LaunchRequest())
        XCTAssertTrue(parse([]).isEmpty)
    }

    func testOptionsTakeTheirValueSeparatelyOrAfterAnEquals() {
        for arguments in [["--sid-model", "8580"], ["--sid-model=8580"]] {
            let request = parse(arguments)
            XCTAssertEqual(request.problems, [])
            XCTAssertEqual(request.overrides.machine?.sidModel, "8580")
        }
    }

    func testMachineAndAudioOptions() {
        let request = parse(["--ntsc", "--no-drive", "--mute"])
        XCTAssertEqual(request.problems, [])
        XCTAssertEqual(request.overrides.machine?.videoStandard, "NTSC")
        XCTAssertEqual(request.overrides.machine?.drive, false)
        XCTAssertEqual(request.overrides.audio?.muted, true)
        XCTAssertEqual(parse(["--pal", "--drive"]).overrides.machine?.videoStandard, "PAL")
        XCTAssertEqual(parse(["--drive"]).overrides.machine?.drive, true)
        XCTAssertNil(parse(["--drive"]).overrides.machine?.videoStandard)
    }

    func testAFileAndWhatToDoWithIt() {
        let request = parse(["game.prg", "--no-run"])
        XCTAssertEqual(request.problems, [])
        XCTAssertEqual(request.file, URL(filePath: "/work/dir/game.prg"))
        XCTAssertTrue(request.noRun)
        XCTAssertFalse(parse(["/abs/x.d64"]).noRun)
        XCTAssertEqual(parse(["/abs/x.d64"]).file, URL(filePath: "/abs/x.d64"))
    }

    func testPathsResolveAgainstTheLaunchDirectory() {
        let request = parse([
            "--rom-dir", "roms", "--basic", "/b/basic.rom", "--kernal=k.rom",
            "--chargen", "../c.rom", "--drive-rom", "d.rom",
            "--disk", "a.d64", "--disk", "b.d64", "--state", "s.state",
        ])
        // --state cannot be combined with --disk; check the paths on their own.
        XCTAssertEqual(request.overrides.paths?.romDirectory, "/work/dir/roms")
        XCTAssertEqual(request.overrides.paths?.basicROM, "/b/basic.rom")
        XCTAssertEqual(request.overrides.paths?.kernalROM, "/work/dir/k.rom")
        XCTAssertEqual(request.overrides.paths?.chargenROM, "/work/c.rom")
        XCTAssertEqual(request.overrides.paths?.drive1541ROM, "/work/dir/d.rom")
        XCTAssertEqual(
            request.disks, [URL(filePath: "/work/dir/a.d64"), URL(filePath: "/work/dir/b.d64")])
        XCTAssertEqual(request.state, URL(filePath: "/work/dir/s.state"))
    }

    func testLabels() {
        let request = parse(["--labels", "build/main.lbl"])
        XCTAssertEqual(request.problems, [])
        XCTAssertEqual(request.labels, URL(filePath: "/work/dir/build/main.lbl"))
        XCTAssertTrue(request.hasActions)
        XCTAssertEqual(parse(["--labels=/abs/x.vs"]).labels, URL(filePath: "/abs/x.vs"))
        XCTAssertEqual(problems(["--labels"]), ["--labels needs a value."])
        XCTAssertEqual(
            problems(["--labels", "a", "--labels", "b"]), ["--labels was given twice."])
        // It goes with a file, a disk or a state.
        XCTAssertEqual(problems(["--labels", "a.lbl", "game.prg"]), [])
        XCTAssertEqual(problems(["--labels", "a.lbl", "--state", "s.state"]), [])
        XCTAssertTrue(LaunchArguments.helpText.contains("--labels FILE"))
    }

    func testDoubleDashEndsOptions() {
        let request = parse(["--ntsc", "--", "--odd name.prg"])
        XCTAssertEqual(request.problems, [])
        XCTAssertEqual(request.file, URL(filePath: "/work/dir/--odd name.prg"))
        XCTAssertEqual(request.overrides.machine?.videoStandard, "NTSC")
    }

    func testAnOptionTakesTheNextArgumentWhateverItLooksLike() {
        XCTAssertEqual(parse(["--kernal", "--weird"]).overrides.paths?.kernalROM, "/work/dir/--weird")
    }

    func testHelpAndVersion() {
        XCTAssertTrue(parse(["--help"]).showHelp)
        XCTAssertTrue(parse(["--version"]).showVersion)
        // They win over anything else, including mistakes.
        let request = parse(["--bogus", "--help"])
        XCTAssertTrue(request.showHelp)
        XCTAssertTrue(LaunchArguments.helpText.contains("--sid-model"))
        XCTAssertTrue(LaunchArguments.helpText.contains("--no-drive"))
    }

    func testErrorsNameTheArgument() {
        XCTAssertEqual(problems(["--bogus"]), ["Unknown option --bogus."])
        XCTAssertEqual(problems(["-x"]), ["Unknown option -x."])
        XCTAssertEqual(problems(["--sid-model"]), ["--sid-model needs a value."])
        XCTAssertEqual(problems(["--sid-model="]), ["--sid-model needs a value."])
        XCTAssertEqual(
            problems(["--sid-model", "9000"]), ["--sid-model: \"9000\" is not 6581 or 8580."])
        XCTAssertEqual(problems(["--ntsc=1"]), ["--ntsc takes no value."])
        XCTAssertEqual(problems(["a.prg", "b.prg"]), ["Unexpected argument b.prg: only one file can be opened."])
    }

    func testAbbreviationsAreNotAccepted() {
        XCTAssertEqual(problems(["--sid"]), ["Unknown option --sid."])
        XCTAssertEqual(problems(["--nt"]), ["Unknown option --nt."])
    }

    func testRepeatsAndConflictsAreErrors() {
        XCTAssertEqual(problems(["--ntsc", "--pal"]), ["--pal conflicts with --ntsc."])
        XCTAssertEqual(problems(["--drive", "--no-drive"]), ["--no-drive conflicts with --drive."])
        XCTAssertEqual(problems(["--ntsc", "--ntsc"]), ["--ntsc was given twice."])
        XCTAssertEqual(
            problems(["--sid-model", "6581", "--sid-model", "8580"]),
            ["--sid-model was given twice."])
        // Disks may be repeated: they go in the disk list together.
        XCTAssertEqual(problems(["--disk", "a.d64", "--disk", "b.d64"]), [])
    }

    func testCombinationsThatMeanNothing() {
        XCTAssertEqual(problems(["--no-run"]), ["--no-run needs a file to open."])
        XCTAssertEqual(
            problems(["--state", "s.state", "a.prg"]),
            ["--state cannot be combined with a file or --disk."])
        XCTAssertEqual(
            problems(["--state", "s.state", "--disk", "a.d64"]),
            ["--state cannot be combined with a file or --disk."])
        XCTAssertEqual(
            problems(["--disk", "a.d64", "--no-drive"]), ["--disk needs the drive, but --no-drive was given."])
    }

    func testEveryProblemIsReported() {
        XCTAssertEqual(problems(["--bogus", "--sid-model", "1", "--nope"]).count, 3)
    }

    func testMacOSArgumentsAreIgnoredWithTheirValues() {
        let request = parse([
            "-NSDocumentRevisionsDebugMode", "YES", "-ApplePersistenceIgnoreState", "YES",
            "-AppleLanguages", "(en)", "-psn_0_12345", "--ntsc", "game.prg",
        ])
        XCTAssertEqual(request.problems, [])
        XCTAssertEqual(request.overrides.machine?.videoStandard, "NTSC")
        XCTAssertEqual(request.file, URL(filePath: "/work/dir/game.prg"))
    }

    // MARK: Overlay

    func testOverridesLieOverTheFileWithoutLosingTheRest() {
        var file = Configuration.default
        file.machine?.drive = true
        let request = parse(["--ntsc", "--rom-dir", "/r", "--mute"])
        let effective = file.applying(request.overrides)
        XCTAssertEqual(effective.machine?.videoStandard, "NTSC")
        XCTAssertEqual(effective.machine?.sidModel, "6581")
        XCTAssertEqual(effective.machine?.drive, true)
        XCTAssertEqual(effective.paths?.romDirectory, "/r")
        XCTAssertEqual(effective.paths?.basicROM, file.paths?.basicROM)
        XCTAssertEqual(effective.audio?.muted, true)
        XCTAssertEqual(effective.video, file.video)
        XCTAssertEqual(file.applying(LaunchRequest().overrides), file)
    }

    func testOverridesCreateMissingSections() {
        let file = Configuration(schemaVersion: Configuration.currentSchemaVersion)
        let effective = file.applying(parse(["--ntsc", "--mute", "--basic", "/b"]).overrides)
        XCTAssertEqual(effective.machine?.videoStandard, "NTSC")
        XCTAssertEqual(effective.audio?.muted, true)
        XCTAssertEqual(effective.paths?.basicROM, "/b")
    }
}
