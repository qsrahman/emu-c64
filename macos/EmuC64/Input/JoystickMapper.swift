import C64Core

/// The five switches of a joystick, as C64_JOY_* bits.
struct JoystickSwitches: OptionSet, Hashable, Sendable {
    let rawValue: UInt32

    static let up = JoystickSwitches(rawValue: C64_JOY_UP)
    static let down = JoystickSwitches(rawValue: C64_JOY_DOWN)
    static let left = JoystickSwitches(rawValue: C64_JOY_LEFT)
    static let right = JoystickSwitches(rawValue: C64_JOY_RIGHT)
    static let fire = JoystickSwitches(rawValue: C64_JOY_FIRE)

    /// The keyboard as a joystick: arrows and Space, by Mac key code.
    static let keys: [UInt16: JoystickSwitches] = [
        126: .up, 125: .down, 123: .left, 124: .right, 49: .fire,
    ]
}

/// A game controller's state, without GameController types.
struct PadState: Equatable, Sendable {
    var dpad = JoystickSwitches()
    var stickX = 0.0
    /// Positive is up.
    var stickY = 0.0
    var fire = false
    var secondary = false

    func switches(deadZone: Double, jumpButton: Bool) -> JoystickSwitches {
        var switches = dpad
        if stickX < -deadZone { switches.insert(.left) }
        if stickX > deadZone { switches.insert(.right) }
        if stickY > deadZone { switches.insert(.up) }
        if stickY < -deadZone { switches.insert(.down) }
        if fire { switches.insert(.fire) }
        if secondary {
            switches.insert(jumpButton ? .up : .fire)
        }
        return switches
    }
}

/// Everything the machine's input lines are told.
/// What a pair of paddles reads as, 0 to 255 each.
struct PaddleValues: Equatable, Sendable {
    var x: UInt8
    var y: UInt8
    static let none = PaddleValues(x: 255, y: 255)
}

struct InputState: Equatable, Sendable {
    var keys: Set<C64KeyID> = []
    var port1 = JoystickSwitches()
    var port2 = JoystickSwitches()
    /// Set for a port with paddles on it, which the machine reads through the SID.
    var paddles1: PaddleValues?
    var paddles2: PaddleValues?
    /// Shots a second while fire is held; 0 leaves fire as it is.
    var autofireRate = 0
}
