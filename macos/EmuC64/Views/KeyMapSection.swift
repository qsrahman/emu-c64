import SwiftUI

/// The user's own keys: a list of them, and a way to add one by pressing it.
struct KeyMapSection: View {
    let model: AppModel
    @State private var captured: (code: UInt16, name: String)?
    @State private var target = C64KeyID.runStop
    @State private var monitor: Any?

    var body: some View {
        Section("Your own keys") {
            ForEach(model.inputSettings.keyMap, id: \.keyCode) { entry in
                LabeledContent("\(entry.macName) presses \(title(entry.key))") {
                    Button("Remove", systemImage: "minus.circle") {
                        var settings = model.inputSettings
                        settings.keyMap.removeAll { $0.keyCode == entry.keyCode }
                        model.setInputSettings(settings)
                    }
                    .labelStyle(.iconOnly)
                    .buttonStyle(.borderless)
                    .accessibilityLabel("Remove the mapping of \(entry.macName)")
                }
            }
            HStack {
                Button(prompt) { monitor == nil ? listen() : stop() }
                    .help("Click, then press the Mac key to set. Click again to cancel.")
                Picker("presses", selection: $target) {
                    ForEach(C64KeyID.named, id: \.key) { Text($0.title).tag($0.key) }
                }
                Button("Add") { add() }
                    .disabled(captured == nil)
            }
        }
        .onDisappear(perform: stop)
    }

    private var prompt: String {
        if monitor != nil { return "Press a key…" }
        return captured.map { "Mac key: \($0.name)" } ?? "Choose a Mac key"
    }

    private func title(_ key: C64KeyID) -> String {
        C64KeyID.named.first { $0.key == key }?.title ?? "?"
    }

    private func listen() {
        monitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { event in
            // Command combinations stay with the menus.
            if event.modifierFlags.contains(.command) { return event }
            captured = (event.keyCode, KeyName.name(of: event))
            stop()
            return nil
        }
    }

    private func stop() {
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
    }

    private func add() {
        guard let captured else { return }
        var settings = model.inputSettings
        settings.setOverride(
            KeyOverride(keyCode: captured.code, macName: captured.name, key: target))
        model.setInputSettings(settings)
        self.captured = nil
    }
}

/// What to call a Mac key.
enum KeyName {
    private static let special: [UInt16: String] = [
        36: "Return", 48: "Tab", 49: "Space", 51: "Delete", 53: "Esc", 76: "Enter",
        115: "Home", 116: "Page Up", 117: "Forward Delete", 119: "End", 121: "Page Down",
        123: "Left Arrow", 124: "Right Arrow", 125: "Down Arrow", 126: "Up Arrow",
        122: "F1", 120: "F2", 99: "F3", 118: "F4", 96: "F5", 97: "F6", 98: "F7", 100: "F8",
        101: "F9", 109: "F10", 103: "F11", 111: "F12",
    ]
    /// The keys of the number pad type the same characters as others, so they are told apart.
    private static let keypad: Set<UInt16> = [65, 67, 69, 75, 78, 81, 82, 83, 84, 85, 86, 87, 88,
        89, 91, 92]

    static func name(of event: NSEvent) -> String {
        name(keyCode: event.keyCode, characters: event.charactersIgnoringModifiers ?? "")
    }

    static func name(keyCode: UInt16, characters: String) -> String {
        if let name = special[keyCode] { return name }
        guard !characters.isEmpty else { return "Key \(keyCode)" }
        let name = characters.uppercased()
        return keypad.contains(keyCode) ? "Keypad \(name)" : name
    }
}
