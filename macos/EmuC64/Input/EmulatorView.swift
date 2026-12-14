import MetalKit

/// The display view, which also takes the keyboard. Keys with Command are left to the menus.
final class EmulatorView: MTKView {
    var input: InputController?
    private var observers: [NSObjectProtocol] = []

    override var acceptsFirstResponder: Bool { true }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        observers.forEach(NotificationCenter.default.removeObserver)
        observers = []
        guard let window else {
            input?.releaseAll()
            return
        }
        window.makeFirstResponder(self)
        let center = NotificationCenter.default
        let losses: [(Notification.Name, AnyObject?)] = [
            (NSWindow.didResignKeyNotification, window),
            (NSApplication.didResignActiveNotification, nil),
        ]
        for (name, object) in losses {
            observers.append(
                center.addObserver(forName: name, object: object, queue: .main) { [weak self] _ in
                    MainActor.assumeIsolated { self?.input?.releaseAll() }
                })
        }
    }

    override func resignFirstResponder() -> Bool {
        input?.releaseAll()
        return super.resignFirstResponder()
    }

    override func mouseDown(with event: NSEvent) {
        window?.makeFirstResponder(self)
    }

    override func keyDown(with event: NSEvent) {
        guard !event.modifierFlags.contains(.command) else {
            super.keyDown(with: event)
            return
        }
        // The C64 repeats keys itself, so the Mac's repeats are ignored.
        if event.isARepeat { return }
        if input?.keyDown(event.keyCode, characters: event.charactersIgnoringModifiers ?? "")
            != true
        {
            super.keyDown(with: event)
        }
    }

    override func keyUp(with event: NSEvent) {
        input?.keyUp(event.keyCode)
    }

    override func flagsChanged(with event: NSEvent) {
        let flags = event.modifierFlags
        // Device-dependent bits tell the two Shift keys apart.
        let left = flags.rawValue & 0x2 != 0
        let right = flags.rawValue & 0x4 != 0
        let either = flags.contains(.shift)
        input?.setModifiers(
            KeyboardMapper.Modifiers(
                leftShift: either && (left || !right), rightShift: either && right,
                control: flags.contains(.control), option: flags.contains(.option)))
    }
}
