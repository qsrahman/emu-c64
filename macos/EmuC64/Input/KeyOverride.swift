/// One Mac key set by the user to press a C64 key, whatever the mapping profile would do with it.
struct KeyOverride: Equatable, Sendable {
    var keyCode: UInt16
    /// What the Mac key was called when it was chosen, for showing it again.
    var macName: String
    var key: C64KeyID
}

extension C64KeyID {
    /// Every key with its name in `config.json` and its label on screen.
    static let named: [(name: String, key: C64KeyID, title: String)] = {
        let plain: [(String, C64KeyID)] = [
            ("a", .a), ("b", .b), ("c", .c), ("d", .d), ("e", .e), ("f", .f), ("g", .g),
            ("h", .h), ("i", .i), ("j", .j), ("k", .k), ("l", .l), ("m", .m), ("n", .n),
            ("o", .o), ("p", .p), ("q", .q), ("r", .r), ("s", .s), ("t", .t), ("u", .u),
            ("v", .v), ("w", .w), ("x", .x), ("y", .y), ("z", .z),
            ("0", .zero), ("1", .one), ("2", .two), ("3", .three), ("4", .four), ("5", .five),
            ("6", .six), ("7", .seven), ("8", .eight), ("9", .nine),
        ]
        let others: [(String, C64KeyID, String)] = [
            ("plus", .plus, "+"), ("minus", .minus, "−"), ("asterisk", .asterisk, "*"),
            ("slash", .slash, "/"), ("equals", .equals, "="), ("colon", .colon, ":"),
            ("semicolon", .semicolon, ";"), ("comma", .comma, ","), ("period", .period, "."),
            ("at", .at, "@"), ("pound", .pound, "£"), ("up-arrow", .upArrow, "↑"),
            ("left-arrow", .leftArrow, "←"), ("space", .space, "SPACE"),
            ("return", .`return`, "RETURN"), ("delete", .delete, "INST/DEL"),
            ("home", .home, "CLR/HOME"), ("cursor-down", .cursorDown, "CRSR ↓"),
            ("cursor-right", .cursorRight, "CRSR →"), ("f1", .f1, "F1"), ("f3", .f3, "F3"),
            ("f5", .f5, "F5"), ("f7", .f7, "F7"), ("run-stop", .runStop, "RUN/STOP"),
            ("restore", .restore, "RESTORE"), ("left-shift", .leftShift, "Left SHIFT"),
            ("right-shift", .rightShift, "Right SHIFT"), ("control", .control, "CTRL"),
            ("commodore", .commodore, "Commodore"),
        ]
        return plain.map { ($0.0, $0.1, $0.0.uppercased()) } + others
    }()
}
