import C64Core

/// The five switches of a joystick, as C64_JOY_* bits.
struct JoystickSwitches: OptionSet, Hashable, Sendable {
    let rawValue: UInt32

    static let up = JoystickSwitches(rawValue: C64_JOY_UP)
    static let down = JoystickSwitches(rawValue: C64_JOY_DOWN)
    static let left = JoystickSwitches(rawValue: C64_JOY_LEFT)
    static let right = JoystickSwitches(rawValue: C64_JOY_RIGHT)
    static let fire = JoystickSwitches(rawValue: C64_JOY_FIRE)
}

/// Which keys are a keyboard joystick.
enum KeyboardJoystickLayout: String, CaseIterable, Sendable {
    case arrows, wasd

    var title: String { self == .arrows ? "Arrows and Space" : "W, A, S, D and Space" }

    /// By Mac key code.
    var keys: [UInt16: JoystickSwitches] {
        switch self {
        case .arrows: [126: .up, 125: .down, 123: .left, 124: .right, 49: .fire]
        case .wasd: [13: .up, 1: .down, 0: .left, 2: .right, 49: .fire]
        }
    }
}

/// The buttons of a game controller that can be given an action.
enum PadButton: String, CaseIterable, Sendable {
    case a, b, x, y
    case leftShoulder = "left-shoulder"
    case rightShoulder = "right-shoulder"
    case leftTrigger = "left-trigger"
    case rightTrigger = "right-trigger"

    var title: String {
        switch self {
        case .a: "Button A"
        case .b: "Button B"
        case .x: "Button X"
        case .y: "Button Y"
        case .leftShoulder: "Left shoulder"
        case .rightShoulder: "Right shoulder"
        case .leftTrigger: "Left trigger"
        case .rightTrigger: "Right trigger"
        }
    }
}

/// What a button does on the C64's joystick.
enum PadAction: String, CaseIterable, Sendable {
    case none, fire, up, down, left, right

    var title: String { rawValue.capitalized }

    var switches: JoystickSwitches {
        switch self {
        case .none: []
        case .fire: .fire
        case .up: .up
        case .down: .down
        case .left: .left
        case .right: .right
        }
    }
}

typealias ButtonMap = [PadButton: PadAction]

extension Dictionary where Key == PadButton, Value == PadAction {
    /// Fire on A, B, X and the right trigger.
    static let standard: ButtonMap = [.a: .fire, .b: .fire, .x: .fire, .rightTrigger: .fire]
}

/// A game controller's state, without GameController types.
struct PadState: Equatable, Sendable {
    var dpad = JoystickSwitches()
    var stickX = 0.0
    /// Positive is up.
    var stickY = 0.0
    var buttons: Set<PadButton> = []

    func switches(deadZone: Double, map: ButtonMap) -> JoystickSwitches {
        var switches = dpad
        if stickX < -deadZone { switches.insert(.left) }
        if stickX > deadZone { switches.insert(.right) }
        if stickY > deadZone { switches.insert(.up) }
        if stickY < -deadZone { switches.insert(.down) }
        for button in buttons {
            switches.formUnion((map[button] ?? .none).switches)
        }
        return switches
    }
}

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
