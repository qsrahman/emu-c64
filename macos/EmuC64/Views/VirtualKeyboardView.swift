import SwiftUI

/// The C64 keyboard on screen, for keys a Mac lacks. SHIFT, CTRL and the Commodore key stay down
/// until clicked again.
struct VirtualKeyboardView: View {
    private struct Key: Identifiable {
        let label: String
        let code: C64KeyID
        var width: CGFloat = 1
        var latches = false
        var id: String { label }
    }

    private static let rows: [[Key]] = [
        [
            Key(label: "←", code: .leftArrow), Key(label: "1", code: .one),
            Key(label: "2", code: .two), Key(label: "3", code: .three),
            Key(label: "4", code: .four), Key(label: "5", code: .five),
            Key(label: "6", code: .six), Key(label: "7", code: .seven),
            Key(label: "8", code: .eight), Key(label: "9", code: .nine),
            Key(label: "0", code: .zero), Key(label: "+", code: .plus),
            Key(label: "−", code: .minus), Key(label: "£", code: .pound),
            Key(label: "CLR", code: .home), Key(label: "DEL", code: .delete),
            Key(label: "F1", code: .f1, width: 1.4),
        ],
        [
            Key(label: "CTRL", code: .control, width: 1.5, latches: true),
            Key(label: "Q", code: .q), Key(label: "W", code: .w), Key(label: "E", code: .e),
            Key(label: "R", code: .r), Key(label: "T", code: .t), Key(label: "Y", code: .y),
            Key(label: "U", code: .u), Key(label: "I", code: .i), Key(label: "O", code: .o),
            Key(label: "P", code: .p), Key(label: "@", code: .at),
            Key(label: "*", code: .asterisk), Key(label: "↑", code: .upArrow),
            Key(label: "RESTORE", code: .restore, width: 1.6),
            Key(label: "F3", code: .f3, width: 1.4),
        ],
        [
            Key(label: "RUN STOP", code: .runStop, width: 1.8), Key(label: "A", code: .a),
            Key(label: "S", code: .s), Key(label: "D", code: .d), Key(label: "F", code: .f),
            Key(label: "G", code: .g), Key(label: "H", code: .h), Key(label: "J", code: .j),
            Key(label: "K", code: .k), Key(label: "L", code: .l), Key(label: ":", code: .colon),
            Key(label: ";", code: .semicolon), Key(label: "=", code: .equals),
            Key(label: "RETURN", code: .`return`, width: 2.3),
            Key(label: "F5", code: .f5, width: 1.4),
        ],
        [
            Key(label: "C=", code: .commodore, width: 1.4, latches: true),
            Key(label: "SHIFT", code: .leftShift, width: 1.8, latches: true),
            Key(label: "Z", code: .z), Key(label: "X", code: .x), Key(label: "C", code: .c),
            Key(label: "V", code: .v), Key(label: "B", code: .b), Key(label: "N", code: .n),
            Key(label: "M", code: .m), Key(label: ",", code: .comma),
            Key(label: ".", code: .period), Key(label: "/", code: .slash),
            Key(label: "CRSR ↓", code: .cursorDown, width: 1.4),
            Key(label: "CRSR →", code: .cursorRight, width: 1.4),
            Key(label: "F7", code: .f7, width: 1.4),
        ],
        [Key(label: "SPACE", code: .space, width: 9)],
    ]

    let input: InputController
    @State private var latched: Set<C64KeyID> = []

    var body: some View {
        VStack(spacing: 4) {
            ForEach(Self.rows.indices, id: \.self) { row in
                HStack(spacing: 4) {
                    ForEach(Self.rows[row]) { key in
                        Button {
                            click(key)
                        } label: {
                            Text(key.label)
                                .font(.caption)
                                .frame(width: 30 * key.width, height: 30)
                        }
                        .tint(latched.contains(key.code) ? .accentColor : nil)
                        .accessibilityLabel(key.label)
                        .accessibilityAddTraits(latched.contains(key.code) ? .isSelected : [])
                    }
                }
            }
        }
        .padding(12)
        .onDisappear {
            latched.forEach { input.setScreenKey($0, pressed: false) }
            latched = []
        }
    }

    private func click(_ key: Key) {
        if key.latches {
            let down = !latched.contains(key.code)
            if down {
                latched.insert(key.code)
            } else {
                latched.remove(key.code)
            }
            input.setScreenKey(key.code, pressed: down)
        } else {
            input.setScreenKey(key.code, pressed: true)
            Task {
                // Long enough for the KERNAL's scan, sixty times a second, to see it.
                try? await Task.sleep(for: .milliseconds(80))
                input.setScreenKey(key.code, pressed: false)
            }
        }
    }
}

#if DEBUG
    #Preview("Keyboard") {
        VirtualKeyboardView(input: AppModel.preview().input)
    }
#endif
