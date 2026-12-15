import MetalKit

/// The display view, which also takes the keyboard. Keys with Command are left to the menus.
final class EmulatorView: MTKView {
    var input: InputController? {
        didSet {
            input?.captureHandler = { [weak self] captured in self?.setCaptured(captured) }
        }
    }
    private var pointerHidden = false
    private var observers: [NSObjectProtocol] = []
    /// The window keeps this shape, so no space is left beside the picture.
    var pictureSize = CGSize.zero {
        didSet {
            if pictureSize != oldValue { fitWindowSoon() }
        }
    }

    /// Later, because the window must not be resized in the middle of drawing or layout.
    private func fitWindowSoon() {
        DispatchQueue.main.async { [weak self] in self?.fitWindow() }
    }

    private func fitWindow() {
        guard let window, pictureSize.width > 0, pictureSize.height > 0 else { return }
        // With the content under the toolbar, its shape would include the toolbar's height.
        window.styleMask.remove(.fullSizeContentView)
        window.contentAspectRatio = pictureSize
        guard !window.styleMask.contains(.fullScreen), let content = window.contentView else {
            return
        }
        let height = content.frame.height
        window.setContentSize(
            CGSize(
                width: (height * pictureSize.width / pictureSize.height).rounded(), height: height))
    }

    override var acceptsFirstResponder: Bool { true }

    /// The machine's state in words; the picture itself cannot be read aloud.
    var statusSummary = ""

    // SwiftUI's accessibility modifiers do not reach a hosted NSView, so the view says what it is.
    override func isAccessibilityElement() -> Bool { true }
    override func accessibilityRole() -> NSAccessibility.Role? { .image }
    override func accessibilityLabel() -> String? { "Commodore 64 display" }
    override func accessibilityValue() -> Any? { statusSummary }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        observers.forEach(NotificationCenter.default.removeObserver)
        observers = []
        guard let window else {
            input?.releaseAll()
            return
        }
        window.makeFirstResponder(self)
        fitWindowSoon()
        let center = NotificationCenter.default
        observers.append(
            center.addObserver(
                forName: NSWindow.didExitFullScreenNotification, object: window, queue: .main
            ) { [weak self] _ in
                MainActor.assumeIsolated { self?.fitWindowSoon() }
            })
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

    /// While a 1351 is captured the pointer is hidden and does not move on the screen, so it cannot
    /// leave the window.
    private func setCaptured(_ captured: Bool) {
        CGAssociateMouseAndMouseCursorPosition(captured ? 0 : 1)
        if captured != pointerHidden {
            pointerHidden = captured
            if captured { NSCursor.hide() } else { NSCursor.unhide() }
        }
    }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(
            NSTrackingArea(
                rect: .zero, options: [.mouseMoved, .activeInKeyWindow, .inVisibleRect],
                owner: self))
    }

    private func pointerMoved(_ event: NSEvent) {
        guard let input else { return }
        input.mouseMoved(dx: event.deltaX, dy: event.deltaY)
        let place = convert(event.locationInWindow, from: nil)
        if bounds.width > 0 && bounds.height > 0 {
            input.pointerMoved(
                to: CGPoint(x: place.x / bounds.width, y: 1 - place.y / bounds.height))
        }
    }

    override func mouseMoved(with event: NSEvent) { pointerMoved(event) }
    override func mouseDragged(with event: NSEvent) { pointerMoved(event) }
    override func rightMouseDragged(with event: NSEvent) { pointerMoved(event) }

    override func mouseDown(with event: NSEvent) {
        window?.makeFirstResponder(self)
        guard let input else { return }
        // The click that captures the mouse is not a button press.
        if input.mousePort != nil && !input.mouseCaptured {
            input.setMouseCaptured(true)
        } else {
            input.mouseButton(left: true)
        }
    }

    override func mouseUp(with event: NSEvent) { input?.mouseButton(left: false) }
    override func rightMouseDown(with event: NSEvent) { input?.mouseButton(right: true) }
    override func rightMouseUp(with event: NSEvent) { input?.mouseButton(right: false) }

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
