import MetalKit

/// The display view, which also takes the keyboard. Keys with Command are left to the menus.
final class EmulatorView: MTKView {
    var input: InputController? {
        didSet {
            input?.captureHandler = { [weak self] captured in self?.setCaptured(captured) }
        }
    }
    private var pointerHidden = false
    private var sizeBeforeResize = CGSize.zero
    private var keepWidth = false
    private var observers: [NSObjectProtocol] = []
    /// The window is fitted around this shape, so no space is left beside the picture.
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
        // A view not laid out yet has no height to fit around.
        guard let window, pictureSize.width > 0, pictureSize.height > 0, bounds.height > 0 else {
            return
        }
        // With the content under the toolbar, its shape would include the toolbar's height.
        window.styleMask.remove(.fullSizeContentView)
        // Or the view still has its height from under the toolbar.
        window.layoutIfNeeded()
        guard !window.styleMask.contains(.fullScreen), let content = window.contentView else {
            return
        }
        // The status bar under the picture keeps its height at every size, so the window as a
        // whole has no fixed shape to give AppKit.
        let size = Self.contentSize(
            fitting: content.frame.size, view: bounds.height, picture: pictureSize,
            keepingWidth: keepWidth)
        keepWidth = false
        window.setContentSize(size)
    }

    /// The content size that leaves the picture's view, `view` points high now, in the picture's
    /// shape: from its height, or from the width if that is what was dragged.
    static func contentSize(
        fitting content: CGSize, view: CGFloat, picture: CGSize, keepingWidth: Bool
    ) -> CGSize {
        let below = content.height - view
        if keepingWidth {
            let height = (content.width * picture.height / picture.width).rounded()
            return CGSize(width: content.width, height: height + below)
        }
        let width = (view * picture.width / picture.height).rounded()
        return CGSize(width: width, height: content.height)
    }

    /// Draws as often as the display refreshes, 120 times a second on a ProMotion one. The machine
    /// makes 50 or nearly 60 frames a second, and a picture drawn at the same rate shows one
    /// frame in eighteen too late for the next draw: the machine publishes two between draws, and
    /// the older is never shown. Drawn twice as often, each is taken as it comes.
    private func matchDisplayRate() {
        preferredFramesPerSecond = window?.screen?.maximumFramesPerSecond ?? 60
    }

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
        fitWindowSoon()
        matchDisplayRate()
        let center = NotificationCenter.default
        observers.append(
            center.addObserver(
                forName: NSWindow.didChangeScreenNotification, object: window, queue: .main
            ) { [weak self] _ in
                MainActor.assumeIsolated { self?.matchDisplayRate() }
            })
        observers.append(
            center.addObserver(
                forName: NSWindow.didExitFullScreenNotification, object: window, queue: .main
            ) { [weak self] _ in
                MainActor.assumeIsolated { self?.fitWindowSoon() }
            })
        observers.append(
            center.addObserver(
                forName: NSWindow.willStartLiveResizeNotification, object: window, queue: .main
            ) { [weak self] _ in
                MainActor.assumeIsolated {
                    self?.sizeBeforeResize = self?.window?.frame.size ?? .zero
                }
            })
        observers.append(
            center.addObserver(
                forName: NSWindow.didEndLiveResizeNotification, object: window, queue: .main
            ) { [weak self] _ in
                MainActor.assumeIsolated {
                    guard let self, let size = self.window?.frame.size else { return }
                    self.keepWidth = size.height == self.sizeBeforeResize.height
                    self.fitWindowSoon()
                }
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
