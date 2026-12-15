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
    private var observers: [NSObjectProtocol] = []

    init(send: @escaping (InputState) -> Void) {
        self.send = send
    }

    func apply(_ new: InputSettings) {
        // A key held across a profile change could otherwise never be released.
        if new.profile != settings.profile {
            mapper.releaseAll()
        }
        settings = new
        mapper.profile = new.profile
        joystickKeys = [:]
        update()
    }

    var usesKeyboardJoystick: Bool {
        settings.port1 == .keyboard || settings.port2 == .keyboard
    }

    // MARK: Keyboard

    func keyDown(_ keyCode: UInt16, characters: String) -> Bool {
        if usesKeyboardJoystick, let direction = JoystickSwitches.keys[keyCode] {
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

    /// For focus loss and deactivation: the key-up events will never arrive.
    func releaseAll() {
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
            pads.append((id, PadState()))
            controller.handlerQueue = .main
            gamepad.valueChangedHandler = { [weak self] gamepad, _ in
                let state = PadState(gamepad)
                MainActor.assumeIsolated { self?.setPad(id, state) }
            }
        }
        update()
    }

    func setPad(_ id: ObjectIdentifier, _ state: PadState) {
        if let index = pads.firstIndex(where: { $0.id == id }) {
            pads[index].state = state
        } else {
            pads.append((id, state))
        }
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
            $0.state.switches(deadZone: settings.deadZone, jumpButton: settings.jumpButton)
        }[...]
        func switches(for device: PortDevice) -> JoystickSwitches {
            switch device {
            case .none: []
            case .keyboard: keyboard
            case .controller: spare.popFirst() ?? []
            }
        }
        state.port2 = switches(for: settings.port2)
        state.port1 = switches(for: settings.port1)
        state.autofireRate = settings.autofire ? settings.autofireRate : 0
        return state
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
        fire =
            gamepad.buttonA.isPressed || gamepad.buttonX.isPressed
            || gamepad.rightTrigger.isPressed
        secondary = gamepad.buttonB.isPressed
    }
}
