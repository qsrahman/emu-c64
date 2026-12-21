import AppKit

/// Puts each of the app's other windows over the middle of the main one as it opens. The scene
/// modifier for this needs macOS 15.
@MainActor
final class WindowPlacer {
    /// The windows already put in place: one that is only brought forward stays where it is.
    private var placed: Set<ObjectIdentifier> = []

    /// Only the emulator's window comes back at the next launch. The utility windows (Debugger,
    /// Media, Save States, Keyboard, Settings) open on request, so they are kept out of the
    /// state macOS restores.
    static func excludeFromRestoration(_ window: NSWindow) {
        guard !(window is NSPanel), window.identifier?.rawValue != "main" else { return }
        window.isRestorable = false
    }

    func windowBecameKey(_ window: NSWindow) {
        Self.excludeFromRestoration(window)
        // Not the panels: alerts and file panels place themselves, and popovers have no title.
        guard !(window is NSPanel), window.styleMask.contains(.titled), window.sheetParent == nil,
            window.identifier?.rawValue != "main",
            !placed.contains(ObjectIdentifier(window)),
            let main = NSApplication.shared.windows.first(where: {
                $0.identifier?.rawValue == "main"
            }),
            let screen = main.screen
        else { return }
        placed.insert(ObjectIdentifier(window))
        window.setFrameOrigin(
            Self.origin(of: window.frame.size, over: main.frame, within: screen.visibleFrame))
    }

    func windowWillClose(_ window: NSWindow) {
        placed.remove(ObjectIdentifier(window))
    }

    /// Centered over `main`, but not off the screen. One too large for the screen keeps its title
    /// bar, at the top, in reach.
    static func origin(of size: CGSize, over main: CGRect, within screen: CGRect) -> CGPoint {
        let x = max(min(main.midX - size.width / 2, screen.maxX - size.width), screen.minX)
        let y = min(max(main.midY - size.height / 2, screen.minY), screen.maxY - size.height)
        return CGPoint(x: x.rounded(), y: y.rounded())
    }
}
