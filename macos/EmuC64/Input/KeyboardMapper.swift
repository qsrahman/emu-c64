/// Turns Mac key events into the set of C64 keys held down. A value type with no AppKit in it, so
/// that it can be tested.
struct KeyboardMapper {
    /// What one held Mac key stands for.
    private struct Binding {
        let keyCode: UInt16
        let key: C64KeyID
        /// true or false forces the C64's shift; nil leaves it to the Mac's shift keys.
        let shift: Bool?
    }

    struct Modifiers: Equatable {
        var leftShift = false
        var rightShift = false
        var control = false
        var option = false
    }

    var profile = KeyboardProfile.symbolic
    var modifiers = Modifiers()
    /// The user's own keys, which come before both profiles. Shift stays as the Mac has it.
    var overrides: [UInt16: C64KeyID] = [:]
    private var held: [Binding] = []

    /// `characters` is what the key types with Shift applied and other modifiers ignored. Returns
    /// false for a key that means nothing to the C64.
    @discardableResult
    mutating func keyDown(_ keyCode: UInt16, characters: String) -> Bool {
        held.removeAll { $0.keyCode == keyCode }  // a repeat must not stack up
        guard let binding = binding(for: keyCode, characters: characters) else { return false }
        held.append(binding)
        return true
    }

    mutating func keyUp(_ keyCode: UInt16) {
        held.removeAll { $0.keyCode == keyCode }
    }

    mutating func releaseAll() {
        held = []
        modifiers = Modifiers()
    }

    var pressed: Set<C64KeyID> {
        var keys = Set(held.map(\.key))
        // The most recently pressed key that needs a particular shift state wins.
        switch held.last(where: { $0.shift != nil })?.shift {
        case true?:
            keys.insert(.leftShift)
        case false?:
            break
        case nil:
            if modifiers.leftShift { keys.insert(.leftShift) }
            if modifiers.rightShift { keys.insert(.rightShift) }
        }
        if modifiers.control { keys.insert(.control) }
        if modifiers.option { keys.insert(.commodore) }
        return keys
    }

    private func binding(for keyCode: UInt16, characters: String) -> Binding? {
        if let key = overrides[keyCode] {
            return Binding(keyCode: keyCode, key: key, shift: nil)
        }
        if let (key, shift) = Self.special[keyCode] {
            return Binding(keyCode: keyCode, key: key, shift: shift)
        }
        switch profile {
        case .positional:
            return Self.positional[keyCode].map { Binding(keyCode: keyCode, key: $0, shift: nil) }
        case .symbolic:
            guard let character = characters.first, let (key, shift) = Self.symbol(character)
            else { return nil }
            return Binding(keyCode: keyCode, key: key, shift: shift)
        }
    }

    /// Keys that mean the same in both profiles, by Mac key code.
    private static let special: [UInt16: (C64KeyID, Bool?)] = [
        36: (.`return`, nil), 76: (.`return`, nil),
        51: (.delete, nil), 117: (.delete, true),  // forward delete is INST
        53: (.runStop, nil),
        115: (.home, nil), 119: (.home, true),  // End is CLR
        124: (.cursorRight, nil), 123: (.cursorRight, true),
        125: (.cursorDown, nil), 126: (.cursorDown, true),
        122: (.f1, nil), 120: (.f1, true), 99: (.f3, nil), 118: (.f3, true),
        96: (.f5, nil), 97: (.f5, true), 98: (.f7, nil), 100: (.f7, true),
        116: (.restore, nil), 101: (.restore, nil),  // Page Up, F9
    ]

    /// US ANSI key codes to the key in the same place on a C64.
    private static let positional: [UInt16: C64KeyID] = [
        50: .leftArrow, 18: .one, 19: .two, 20: .three, 21: .four, 23: .five, 22: .six, 26: .seven,
        28: .eight, 25: .nine, 29: .zero, 27: .plus, 24: .minus,
        48: .control, 12: .q, 13: .w, 14: .e, 15: .r, 17: .t, 16: .y, 32: .u, 34: .i, 31: .o,
        35: .p, 33: .at, 30: .asterisk, 42: .upArrow,
        0: .a, 1: .s, 2: .d, 3: .f, 5: .g, 4: .h, 38: .j, 40: .k, 37: .l, 41: .colon,
        39: .semicolon,
        6: .z, 7: .x, 8: .c, 9: .v, 11: .b, 45: .n, 46: .m, 43: .comma, 47: .period, 44: .slash,
        49: .space, 10: .pound, 121: .equals,
    ]

    private static let letters: [C64KeyID] = [
        .a, .b, .c, .d, .e, .f, .g, .h, .i, .j, .k, .l, .m, .n, .o, .p, .q, .r, .s, .t, .u, .v,
        .w, .x, .y, .z,
    ]

    private static let symbols: [Character: (C64KeyID, Bool)] = [
        "0": (.zero, false), "1": (.one, false), "2": (.two, false), "3": (.three, false),
        "4": (.four, false), "5": (.five, false), "6": (.six, false), "7": (.seven, false),
        "8": (.eight, false), "9": (.nine, false),
        "!": (.one, true), "\"": (.two, true), "#": (.three, true), "$": (.four, true),
        "%": (.five, true), "&": (.six, true), "'": (.seven, true), "(": (.eight, true),
        ")": (.nine, true),
        "+": (.plus, false), "-": (.minus, false), "*": (.asterisk, false), "/": (.slash, false),
        "=": (.equals, false), ":": (.colon, false), "[": (.colon, true),
        ";": (.semicolon, false), "]": (.semicolon, true), ",": (.comma, false),
        "<": (.comma, true), ".": (.period, false), ">": (.period, true), "?": (.slash, true),
        "@": (.at, false), "^": (.upArrow, false), "_": (.leftArrow, false),
        "`": (.leftArrow, false), "£": (.pound, false), "\\": (.pound, false),
        " ": (.space, false),
    ]

    /// The C64 key, and shift state, that types `character`.
    static func symbol(_ character: Character) -> (C64KeyID, Bool)? {
        if let found = symbols[character] {
            return found
        }
        guard character.isASCII, character.isLetter,
            let value = character.lowercased().first?.asciiValue
        else { return nil }
        return (letters[Int(value - UInt8(ascii: "a"))], character.isUppercase)
    }
}
