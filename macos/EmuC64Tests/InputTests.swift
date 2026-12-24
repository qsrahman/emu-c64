import XCTest

@testable import EmuC64

final class KeyboardMapperTests: XCTestCase {
    private var mapper = KeyboardMapper()

    func testPETSCIINamesAreReadable() {
        XCTAssertEqual(PETSCII.name([0x48, 0xC9, 0x20, 0x31, 0x5F, 0x12, 0xA0, 0x58]), "HI 1←·")
        XCTAssertEqual(PETSCII.text([0x41, 0x42, 0xA0, 0x32, 0x41]), "AB 2A")
    }

    func testSymbolicTypesTheCharacterNotThePosition() {
        // Shift+' on a US Mac types ", which a C64 types with Shift+2.
        mapper.modifiers.leftShift = true
        mapper.keyDown(39, characters: "\"")
        XCTAssertEqual(mapper.pressed, [.two, .leftShift])
        mapper.keyUp(39)
        XCTAssertEqual(mapper.pressed, [.leftShift])
    }

    func testSymbolicCanSuppressTheMacsShift() {
        // Shift+2 on a US Mac types @, which is unshifted on a C64.
        mapper.modifiers.rightShift = true
        mapper.keyDown(19, characters: "@")
        XCTAssertEqual(mapper.pressed, [.at])
    }

    func testPositionalUsesTheKeysPlace() {
        mapper.profile = .positional
        mapper.modifiers.leftShift = true
        mapper.keyDown(39, characters: "\"")
        XCTAssertEqual(mapper.pressed, [.semicolon, .leftShift])
    }

    func testLettersModifiersAndSpecialKeys() {
        mapper.keyDown(0, characters: "a")
        XCTAssertEqual(mapper.pressed, [.a])
        mapper.keyDown(123, characters: "")  // left arrow: shifted cursor right
        XCTAssertEqual(mapper.pressed, [.a, .cursorRight, .leftShift])
        mapper.releaseAll()
        mapper.modifiers = .init(control: true, option: true)
        mapper.keyDown(116, characters: "")  // Page Up
        XCTAssertEqual(mapper.pressed, [.control, .commodore, .restore])
    }

    func testRepeatsDoNotStackAndUnknownKeysAreRefused() {
        XCTAssertTrue(mapper.keyDown(0, characters: "a"))
        XCTAssertTrue(mapper.keyDown(0, characters: "a"))
        mapper.keyUp(0)
        XCTAssertEqual(mapper.pressed, [])
        XCTAssertFalse(mapper.keyDown(200, characters: "€"))
        XCTAssertFalse(mapper.keyDown(200, characters: ""))
    }

    func testKeyUpReleasesEvenIfTheCharacterHasChanged() {
        mapper.keyDown(19, characters: "@")
        mapper.keyUp(19)  // released after Shift, when the same key would read "2"
        XCTAssertEqual(mapper.pressed, [])
    }
}

final class PETSCIITests: XCTestCase {
    func testPastedBASIC() {
        XCTAssertEqual(
            PETSCII.encode("10 print \"Hi\"\r\n20 goto 10\n"),
            Array("10 PRINT \"HI\"\r20 GOTO 10\r".utf8))
        XCTAssertEqual(PETSCII.encode("£_^{}é"), [0x5C, 0x5F, 0x5E])
    }
}

final class JoystickTests: XCTestCase {
    func testSticksNeedToPassTheDeadZone() {
        var pad = PadState()
        pad.stickX = -0.3
        pad.stickY = 0.9
        XCTAssertEqual(pad.switches(deadZone: 0.35, map: .standard), .up)
        XCTAssertEqual(pad.switches(deadZone: 0.2, map: .standard), [.up, .left])
    }

    func testButtonsDoWhatTheyAreMappedTo() {
        let pad = PadState(buttons: [.b, .y])
        XCTAssertEqual(pad.switches(deadZone: 0.5, map: .standard), .fire, "Y does nothing by default")
        var map = ButtonMap.standard
        map[.b] = .up
        map[.y] = .left
        XCTAssertEqual(pad.switches(deadZone: 0.5, map: map), [.up, .left])
        XCTAssertEqual(pad.switches(deadZone: 0.5, map: [:]), [], "a button not listed does nothing")
    }

    func testTheButtonMapIsKeptAndUnknownEntriesAreDropped() throws {
        var settings = InputSettings()
        settings.buttonMap[.y] = .down
        settings.buttonMap[.a] = nil
        XCTAssertEqual(InputSettings(settings.configuration), settings)
        var configuration = settings.configuration
        configuration.buttonMap?["paddle"] = "fire"
        configuration.buttonMap?["x"] = "teleport"
        let loaded = InputSettings(configuration)
        XCTAssertEqual(loaded.buttonMap[.y], .down)
        XCTAssertNil(loaded.buttonMap[.x], "an action that is not known means nothing")
    }

    func testAnOldJumpButtonSettingBecomesBPushingUp() {
        var configuration = InputSettings().configuration
        configuration.buttonMap = nil
        configuration.jumpButton = true
        XCTAssertEqual(InputSettings(configuration).buttonMap[.b], .up)
        configuration.jumpButton = nil
        XCTAssertEqual(InputSettings(configuration).buttonMap, .standard)
    }
}

@MainActor
final class InputControllerTests: XCTestCase {
    private final class Sink {
        var states: [InputState] = []
    }

    private let sink = Sink()
    private lazy var controller = InputController { [sink] in sink.states.append($0) }
    private final class Device {}
    private let first = Device()
    private let second = Device()

    func testKeyboardJoystickTakesItsKeysFromTheKeyboard() {
        var settings = InputSettings()
        settings.port2 = .keyboard
        controller.apply(settings)
        XCTAssertTrue(controller.keyDown(126, characters: ""))
        XCTAssertTrue(controller.keyDown(49, characters: " "))
        XCTAssertEqual(controller.state, InputState(keys: [], port1: [], port2: [.up, .fire]))
        XCTAssertTrue(controller.keyDown(0, characters: "a"))
        XCTAssertEqual(controller.state.keys, [.a])
        controller.keyUp(126)
        XCTAssertEqual(controller.state.port2, .fire)
    }

    func testTheKeyboardJoystickCanUseWASD() {
        var settings = InputSettings()
        settings.port2 = .keyboard
        settings.keyboardJoystick = .wasd
        controller.apply(settings)
        XCTAssertTrue(controller.keyDown(13, characters: "w"))
        XCTAssertEqual(controller.state.port2, .up)
        // The arrows are the C64's cursor keys again.
        XCTAssertTrue(controller.keyDown(125, characters: ""))
        XCTAssertTrue(controller.state.keys.contains(.cursorDown))
        XCTAssertEqual(controller.state.port2, .up)
    }

    func testControllersFillPortsAndReleaseWhenRemoved() {
        var settings = InputSettings()
        settings.port1 = .controller
        controller.apply(settings)
        controller.registerPad(ObjectIdentifier(first))
        controller.setPad(ObjectIdentifier(first), PadState(buttons: [.a]))
        XCTAssertEqual(controller.state.port2, .fire)  // the first serves port 2
        XCTAssertEqual(controller.state.port1, [])
        controller.registerPad(ObjectIdentifier(second))
        controller.setPad(ObjectIdentifier(second), PadState(dpad: .left))
        XCTAssertEqual(controller.state.port1, .left)
        controller.removePad(ObjectIdentifier(first))
        XCTAssertEqual(controller.state.port2, .left)
        controller.removePad(ObjectIdentifier(second))
        XCTAssertEqual(sink.states.last, InputState())
    }

    func testALateChangeFromADisconnectedControllerIsIgnored() {
        var settings = InputSettings()
        settings.port2 = .controller
        controller.apply(settings)
        controller.registerPad(ObjectIdentifier(first))
        controller.setPad(ObjectIdentifier(first), PadState(buttons: [.a]))
        XCTAssertEqual(controller.state.port2, .fire)
        controller.removePad(ObjectIdentifier(first))
        XCTAssertEqual(controller.state.port2, [])
        // The change was already queued when the controller went away.
        controller.setPad(ObjectIdentifier(first), PadState(buttons: [.a]))
        XCTAssertEqual(controller.state.port2, [], "it must not come back holding fire")
        // It can connect again.
        controller.registerPad(ObjectIdentifier(first))
        controller.setPad(ObjectIdentifier(first), PadState(dpad: .left))
        XCTAssertEqual(controller.state.port2, .left)
    }

    func testDeactivatingLetsGoOfControllerButtonsButKeepsTheController() {
        var settings = InputSettings()
        settings.port2 = .controller
        controller.apply(settings)
        controller.registerPad(ObjectIdentifier(first))
        controller.setPad(ObjectIdentifier(first), PadState(dpad: .up, buttons: [.a]))
        XCTAssertEqual(controller.state.port2, [.up, .fire])
        // The app goes to the background: no further events will arrive for the held buttons.
        controller.releaseAll()
        XCTAssertEqual(controller.state.port2, [])
        XCTAssertEqual(sink.states.last, InputState())
        // Back in front, the controller's next change is used.
        controller.setPad(ObjectIdentifier(first), PadState(buttons: [.x]))
        XCTAssertEqual(controller.state.port2, .fire)
    }

    func testReleaseAllAndOnlyChangesAreSent() {
        _ = controller.keyDown(0, characters: "a")
        _ = controller.keyDown(0, characters: "a")
        controller.setScreenKey(.commodore, pressed: true)
        XCTAssertEqual(sink.states.count, 2)
        controller.releaseAll()
        XCTAssertEqual(sink.states.last, InputState())
    }

    func testSwappingPorts() {
        var settings = InputSettings()
        settings.swapPorts()
        XCTAssertEqual(settings.port1, .controller)
        XCTAssertEqual(settings.port2, PortDevice.none)
        XCTAssertEqual(InputSettings(settings.configuration), settings)
        XCTAssertEqual(
            InputSettings(.init(keyboardProfile: "default", deadZone: 7)).deadZone, 0.95)
    }
}

/// From a key held on the host to what a program on the machine reads.
@MainActor
final class InputPathTests: XCTestCase {
    func testAKeyReachesCIA1() throws {
        let frames = try FrameExchange()
        let machine = try Machine(model: MachineModel(), frames: frames)
        // Select the column of "A" and copy what CIA 1 port B reads into the border color. The
        // display is off, so the border is the whole picture.
        var program = SyntheticFirmware.bytes(for: .kernal)
        program.replaceSubrange(
            0..<19,
            with: [
                0xA9, 0xFF, 0x8D, 0x02, 0xDC, 0xA9, 0xFD, 0x8D, 0x00, 0xDC,
                0xAD, 0x01, 0xDC, 0x8D, 0x20, 0xD0, 0x4C, 0x0A, 0xE0,
            ])
        for image in SyntheticFirmware.images {
            let bytes = image.role == .kernal ? program : image.bytes
            try machine.load(FirmwareImage(role: image.role, bytes: bytes, sha256: image.sha256))
        }
        try machine.powerOn()

        func borderPixel() throws -> [UInt8] {
            try machine.run(cycles: 3 * 63 * 312)
            var pixel: [UInt8] = []
            frames.withLatestFrame { frame in
                pixel = Array(UnsafeBufferPointer(start: frame.pixels, count: 3))
            }
            return pixel
        }

        XCTAssertEqual(try borderPixel(), [0x95, 0x95, 0x95])  // $FF: color 15
        machine.apply(InputState(keys: [.a]))
        XCTAssertEqual(try borderPixel(), [0x44, 0x44, 0x44])  // $FB: color 11
        machine.apply(InputState())
        XCTAssertEqual(try borderPixel(), [0x95, 0x95, 0x95])
    }

    func testTypedTextFillsTheBufferOnce() throws {
        let machine = try Machine(model: MachineModel(), frames: try FrameExchange())
        for image in SyntheticFirmware.images {
            try machine.load(image)
        }
        try machine.powerOn()
        try machine.run(cycles: 100)
        XCTAssertEqual(machine.type(PETSCII.encode("HELLO WORLD!")), 10)
        XCTAssertEqual(machine.type([0x41]), 0)
    }
}

final class JoystickPacerTests: XCTestCase {
    func testAQuickFireTapIsHeldLongEnoughToBeSeen() {
        var pacer = JoystickPacer()
        pacer.push([.fire, []])
        pacer.push([[], []])  // released before the machine ran at all
        XCTAssertEqual(pacer.next(at: 1000), [.fire, []])
        XCTAssertNil(pacer.next(at: 1000 + JoystickPacer.holdCycles - 1))
        XCTAssertEqual(pacer.next(at: 1000 + JoystickPacer.holdCycles), [[], []])
        XCTAssertTrue(pacer.isIdle)
    }

    func testANewMachineGetsWhatIsStillHeld() {
        var pacer = JoystickPacer()
        pacer.push([[], .left])
        _ = pacer.next(at: 500_000)
        pacer.restart()
        XCTAssertEqual(pacer.next(at: 0), [[], .left])
    }
}

final class KeyPacerTests: XCTestCase {
    func testAQuickTapIsHeldLongEnoughToBeSeen() {
        var pacer = KeyPacer()
        pacer.push([.a])
        pacer.push([])  // released before the machine ran at all
        XCTAssertEqual(pacer.next(at: 1000), [.a])
        XCTAssertNil(pacer.next(at: 1000 + KeyPacer.holdCycles - 1))
        XCTAssertEqual(pacer.next(at: 1000 + KeyPacer.holdCycles), [])
        XCTAssertTrue(pacer.isIdle)
    }

    func testRepeatedLettersKeepTheGapBetweenThem() {
        var pacer = KeyPacer()
        for keys in [[C64KeyID.l], [], [.l], []] {
            pacer.push(Set(keys))
        }
        var seen: [Set<C64KeyID>] = []
        for tick in 0..<100 {
            if let next = pacer.next(at: UInt64(tick) * 4000) { seen.append(next) }
        }
        XCTAssertEqual(seen, [[.l], [], [.l], []])
    }

    func testANewMachineGetsWhatIsStillHeld() {
        var pacer = KeyPacer()
        pacer.push([.a])
        _ = pacer.next(at: 500_000)
        pacer.restart()  // the cycle count starts again
        XCTAssertEqual(pacer.next(at: 0), [.a])
    }

    func testAFastBurstOfTypingLosesNothing() {
        var pacer = KeyPacer()
        for _ in 0..<200 {
            pacer.push([.a])
            pacer.push([])
        }
        var presses = 0
        var cycles: UInt64 = 0
        while !pacer.isIdle {
            if pacer.next(at: cycles) == [.a] { presses += 1 }
            cycles += KeyPacer.holdCycles
        }
        XCTAssertEqual(presses, 200)
    }
}

final class KeyOverrideTests: XCTestCase {
    func testAnOverrideComesBeforeBothProfilesAndKeepsTheMacsShift() {
        var mapper = KeyboardMapper()
        mapper.overrides = [48: .runStop]  // Tab, which means nothing by itself in symbolic
        for profile in KeyboardProfile.allCases {
            mapper.releaseAll()
            mapper.profile = profile
            mapper.modifiers.leftShift = true
            XCTAssertTrue(mapper.keyDown(48, characters: "\t"))
            XCTAssertEqual(mapper.pressed, [.runStop, .leftShift])
            mapper.keyUp(48)
            XCTAssertEqual(mapper.pressed, [.leftShift])
        }
    }

    func testTheKeyMapIsKeptAndUnknownKeysAreDropped() {
        var settings = InputSettings()
        settings.setOverride(KeyOverride(keyCode: 48, macName: "Tab", key: .runStop))
        settings.setOverride(KeyOverride(keyCode: 48, macName: "Tab", key: .commodore))
        XCTAssertEqual(settings.keyMap.map(\.key), [.commodore])
        XCTAssertEqual(InputSettings(settings.configuration), settings)

        var configuration = settings.configuration
        configuration.keyMap?.append(
            Configuration.KeyMapping(macKey: 50, macName: "`", key: "no-such-key"))
        XCTAssertEqual(InputSettings(configuration), settings)
    }

    func testEveryC64KeyHasOneName() {
        XCTAssertEqual(Set(C64KeyID.named.map(\.key)), Set(C64KeyID.all))
        XCTAssertEqual(C64KeyID.named.count, C64KeyID.all.count)
        XCTAssertEqual(Set(C64KeyID.named.map(\.name)).count, C64KeyID.named.count)
    }

    func testMacKeysAreNamed() {
        XCTAssertEqual(KeyName.name(keyCode: 48, characters: "\t"), "Tab")
        XCTAssertEqual(KeyName.name(keyCode: 0, characters: "a"), "A")
        XCTAssertEqual(KeyName.name(keyCode: 83, characters: "1"), "Keypad 1")
    }
}
