import GameController

/// Collects the keyboard, the on-screen keyboard and game controllers, and hands their combined
/// state to the emulator whenever it changes.
@MainActor
final class InputController {
    private(set) var settings = InputSettings()
    private var mapper = KeyboardMapper()
    private var joystickKeys: [UInt16: JoystickSwitches] = [:]
    private var screenKeys: Set<C64KeyID> = []
    /// Connected controllers in the order they appeared.
    private var pads: [(id: ObjectIdentifier, state: PadState)] = []
    private var sent = InputState()
    private let send: (InputState) -> Void
    /// Port, then counts to the right and down.
    private let sendMouseMove: (Int, Int, Int) -> Void
    private var observers: [NSObjectProtocol] = []

    // The mouse. Captured, its movements are the 1351's; the pointer's place is for paddles.
    private(set) var mouseCaptured = false
    /// Tells the view to hide the pointer and stop it at the window's edge, or to give it back.
    var captureHandler: ((Bool) -> Void)?
    private var buttons: (left: Bool, right: Bool) = (false, false)
    /// The pointer over the picture, each from 0 to 1, y downward.
    private var pointer = CGPoint(x: 0.5, y: 0.5)
    private var residue = CGVector.zero
    /// A 1351 counts one step for each two points the Mac's pointer moves, about one C64 pixel.
    static let countsPerPoint = 0.5

    init(
        send: @escaping (InputState) -> Void,
        sendMouseMove: @escaping (Int, Int, Int) -> Void = { _, _, _ in }
    ) {
        self.send = send
        self.sendMouseMove = sendMouseMove
    }

    func apply(_ new: InputSettings) {
        // A key held across a profile change could otherwise never be released.
        if new.profile != settings.profile || new.keyMap != settings.keyMap {
            mapper.releaseAll()
        }
        settings = new
        mapper.profile = new.profile
        mapper.overrides = Dictionary(
            new.keyMap.map { ($0.keyCode, $0.key) }, uniquingKeysWith: { _, last in last })
        joystickKeys = [:]
        if mouseCaptured && mousePort == nil {
            setMouseCaptured(false)
        }
        update()
    }

    // MARK: Mouse

    /// The port a 1351 is plugged into; port 2 if both have one.
    var mousePort: Int? {
        settings.port2 == .mouse ? 2 : settings.port1 == .mouse ? 1 : nil
    }

    var usesPaddles: Bool {
        settings.port1 == .paddles || settings.port2 == .paddles
    }

    /// Only a port with a mouse can capture it.
    func setMouseCaptured(_ captured: Bool) {
        let captured = captured && mousePort != nil
        guard captured != mouseCaptured else { return }
        mouseCaptured = captured
        residue = .zero
        if captured, let port = mousePort {
            // A mouse that is attached reads its position, not 255, from the start.
            sendMouseMove(port, 0, 0)
        } else if !captured {
            buttons = (false, false)
        }
        captureHandler?(captured)
        update()
    }

    /// Movement of the pointer in points, while captured.
    func mouseMoved(dx: Double, dy: Double) {
        guard mouseCaptured, let port = mousePort else { return }
        residue.dx += dx * Self.countsPerPoint
        residue.dy += dy * Self.countsPerPoint
        let counts = (Int(residue.dx), Int(residue.dy))
        residue.dx -= Double(counts.0)
        residue.dy -= Double(counts.1)
        if counts != (0, 0) {
            sendMouseMove(port, counts.0, counts.1)
        }
    }

    /// Where the pointer is over the picture, each from 0 to 1 with y downward.
    func pointerMoved(to place: CGPoint) {
        pointer = CGPoint(x: min(max(place.x, 0), 1), y: min(max(place.y, 0), 1))
        if usesPaddles { update() }
    }

    func mouseButton(left: Bool? = nil, right: Bool? = nil) {
        buttons = (left ?? buttons.left, right ?? buttons.right)
        update()
    }

    /// What the paddles read as at the pointer's place.
    private var paddleValues: PaddleValues {
        func value(_ position: Double) -> UInt8 {
            let scaled = (position * 255).rounded()
            return UInt8(settings.paddlesReversed ? 255 - scaled : scaled)
        }
        return PaddleValues(x: value(pointer.x), y: value(pointer.y))
    }

    var usesKeyboardJoystick: Bool {
        settings.port1 == .keyboard || settings.port2 == .keyboard
    }

    // MARK: Keyboard

    func keyDown(_ keyCode: UInt16, characters: String) -> Bool {
        if usesKeyboardJoystick, let direction = settings.keyboardJoystick.keys[keyCode] {
            joystickKeys[keyCode] = direction
        } else if !mapper.keyDown(keyCode, characters: characters) {
            return false
        }
        update()
        return true
    }

    func keyUp(_ keyCode: UInt16) {
        joystickKeys[keyCode] = nil
        mapper.keyUp(keyCode)
        update()
    }

    func setModifiers(_ modifiers: KeyboardMapper.Modifiers) {
        mapper.modifiers = modifiers
        update()
    }

    func setScreenKey(_ key: C64KeyID, pressed: Bool) {
        if pressed {
            screenKeys.insert(key)
        } else {
            screenKeys.remove(key)
        }
        update()
    }

    /// For focus loss and deactivation: the key-up events will never arrive. A controller's buttons
    /// are let go too, because the system stops delivering controller events to an app in the
    /// background; the controller's next change sets them again.
    func releaseAll() {
        setMouseCaptured(false)
        buttons = (false, false)
        for index in pads.indices {
            pads[index].state = PadState()
        }
        mapper.releaseAll()
        joystickKeys = [:]
        screenKeys = []
        update()
    }

    // MARK: Controllers

    func startControllerDiscovery() {
        guard observers.isEmpty else { return }
        let center = NotificationCenter.default
        for name in [Notification.Name.GCControllerDidConnect, .GCControllerDidDisconnect] {
            observers.append(
                center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                    MainActor.assumeIsolated { self?.rescanControllers() }
                })
        }
        rescanControllers()
    }

    private func rescanControllers() {
        let connected = GCController.controllers().filter { $0.extendedGamepad != nil }
        // Anything that disappeared releases its switches.
        pads.removeAll { pad in
            !connected.contains { ObjectIdentifier($0) == pad.id }
        }
        for controller in connected {
            let id = ObjectIdentifier(controller)
            guard !pads.contains(where: { $0.id == id }), let gamepad = controller.extendedGamepad
            else { continue }
            registerPad(id)
            controller.handlerQueue = .main
            gamepad.valueChangedHandler = { [weak self] gamepad, _ in
                let state = PadState(gamepad)
                MainActor.assumeIsolated { self?.setPad(id, state) }
            }
        }
        update()
    }

    /// A controller that has appeared. Its changes count from now on.
    func registerPad(_ id: ObjectIdentifier) {
        guard !pads.contains(where: { $0.id == id }) else { return }
        pads.append((id, PadState()))
        update()
    }

    /// A change from a controller. One that is not registered, such as a change queued just
    /// before it disconnected, is ignored: it would otherwise come back holding its buttons.
    func setPad(_ id: ObjectIdentifier, _ state: PadState) {
        guard let index = pads.firstIndex(where: { $0.id == id }) else { return }
        pads[index].state = state
        update()
    }

    func removePad(_ id: ObjectIdentifier) {
        pads.removeAll { $0.id == id }
        update()
    }

    // MARK: Combining

    var state: InputState {
        var state = InputState(keys: mapper.pressed.union(screenKeys))
        let keyboard = joystickKeys.values.reduce(into: JoystickSwitches()) { $0.formUnion($1) }
        // The first controller serves port 2, which most games use; a second serves port 1.
        var spare = pads.map {
            $0.state.switches(deadZone: settings.deadZone, map: settings.buttonMap)
        }[...]
        func switches(for device: PortDevice) -> JoystickSwitches {
            switch device {
            case .none: []
            case .keyboard: keyboard
            case .controller: spare.popFirst() ?? []
            // A mouse's buttons are a joystick's fire and up lines; a paddle's are left and right.
            case .mouse: mouseCaptured ? mouseSwitches : []
            case .paddles: paddleSwitches
            }
        }
        state.port2 = switches(for: settings.port2)
        state.port1 = switches(for: settings.port1)
        state.paddles1 = settings.port1 == .paddles ? paddleValues : nil
        state.paddles2 = settings.port2 == .paddles ? paddleValues : nil
        state.autofireRate = settings.autofire ? settings.autofireRate : 0
        return state
    }

    private var mouseSwitches: JoystickSwitches {
        var switches = JoystickSwitches()
        if buttons.left { switches.insert(.fire) }
        if buttons.right { switches.insert(.up) }
        return switches
    }

    private var paddleSwitches: JoystickSwitches {
        var switches = JoystickSwitches()
        if buttons.left { switches.insert(.left) }
        if buttons.right { switches.insert(.right) }
        return switches
    }

    private func update() {
        let new = state
        guard new != sent else { return }
        sent = new
        send(new)
    }
}

extension PadState {
    init(_ gamepad: GCExtendedGamepad) {
        self.init()
        if gamepad.dpad.up.isPressed { dpad.insert(.up) }
        if gamepad.dpad.down.isPressed { dpad.insert(.down) }
        if gamepad.dpad.left.isPressed { dpad.insert(.left) }
        if gamepad.dpad.right.isPressed { dpad.insert(.right) }
        stickX = Double(gamepad.leftThumbstick.xAxis.value)
        stickY = Double(gamepad.leftThumbstick.yAxis.value)
        let pressed: [(PadButton, GCControllerButtonInput?)] = [
            (.a, gamepad.buttonA), (.b, gamepad.buttonB), (.x, gamepad.buttonX),
            (.y, gamepad.buttonY), (.leftShoulder, gamepad.leftShoulder),
            (.rightShoulder, gamepad.rightShoulder), (.leftTrigger, gamepad.leftTrigger),
            (.rightTrigger, gamepad.rightTrigger),
        ]
        for (button, input) in pressed where input?.isPressed == true {
            buttons.insert(button)
        }
    }
}
