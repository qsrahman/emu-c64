enum KeyboardProfile: String, CaseIterable, Sendable {
    /// The character typed on the Mac is the character typed on the C64.
    case symbolic
    /// Keys are where a C64 has them.
    case positional

    var title: String { self == .symbolic ? "Symbolic" : "Positional" }
}

/// What is plugged into a control port.
enum PortDevice: String, CaseIterable, Sendable {
    case none
    case keyboard
    case controller = "game-controller"
    case mouse
    case paddles

    var title: String {
        switch self {
        case .none: "Nothing"
        case .keyboard: "Keyboard (arrows and Space)"
        case .controller: "Game controller"
        case .mouse: "1351 mouse (click the picture to capture it)"
        case .paddles: "Paddles (the pointer: across and up and down)"
        }
    }
}

struct InputSettings: Equatable, Sendable {
    var profile = KeyboardProfile.symbolic
    var port1 = PortDevice.none
    var port2 = PortDevice.controller
    /// How far a stick must move to count.
    var deadZone = 0.35
    /// Button B also pushes up, which many games use to jump.
    var jumpButton = false
    /// Holding fire shoots again and again.
    var autofire = false
    /// Shots a second while it does. At most 25, so that each press lasts a PAL frame.
    var autofireRate = 10
    /// Moving the pointer to the right turns the paddles the other way.
    var paddlesReversed = false
    static let autofireRates = 1...25

    init() {}

    /// Unknown or missing values mean the defaults.
    init(_ configuration: Configuration.Input?) {
        profile = configuration?.keyboardProfile.flatMap(KeyboardProfile.init) ?? .symbolic
        port1 = configuration?.port1.flatMap(PortDevice.init) ?? .none
        port2 = configuration?.port2.flatMap(PortDevice.init) ?? .controller
        deadZone = min(max(configuration?.deadZone ?? 0.35, 0.05), 0.95)
        jumpButton = configuration?.jumpButton ?? false
        autofire = configuration?.autofire ?? false
        paddlesReversed = configuration?.paddlesReversed ?? false
        autofireRate = min(
            max(configuration?.autofireRate ?? 10, Self.autofireRates.lowerBound),
            Self.autofireRates.upperBound)
    }

    var configuration: Configuration.Input {
        Configuration.Input(
            keyboardProfile: profile.rawValue, port1: port1.rawValue, port2: port2.rawValue,
            deadZone: deadZone, jumpButton: jumpButton, autofire: autofire,
            autofireRate: autofireRate, paddlesReversed: paddlesReversed)
    }

    mutating func swapPorts() {
        (port1, port2) = (port2, port1)
    }
}
