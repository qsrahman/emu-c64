/// Converts host text to what the KERNAL's keyboard buffer holds, for typing pasted text.
enum PETSCII {
    /// Letters of either case become unshifted letters, so that pasted BASIC works. Characters the
    /// C64 cannot type are dropped.
    static func encode(_ text: String) -> [UInt8] {
        var bytes: [UInt8] = []
        // "\r\n" is one Character, so lines are split on any newline.
        for character in text {
            if character.isNewline {
                bytes.append(0x0D)
            } else if character == "£" {
                bytes.append(0x5C)
            } else if let value = character.asciiValue {
                switch value {
                case 0x20...0x40, UInt8(ascii: "["), UInt8(ascii: "]"), UInt8(ascii: "^"):
                    bytes.append(value)
                case UInt8(ascii: "A")...UInt8(ascii: "Z"):
                    bytes.append(value)
                case UInt8(ascii: "a")...UInt8(ascii: "z"):
                    bytes.append(value - 0x20)
                case UInt8(ascii: "_"):
                    bytes.append(0x5F)  // left arrow
                default:
                    break
                }
            }
        }
        return bytes
    }

    /// PETSCII as the machine shows it in its power-on character set. Graphics characters, which
    /// the Mac has no equivalent for, become "·".
    static func text(_ bytes: some Sequence<UInt8>) -> String {
        String(
            bytes.map { byte -> Character in
                switch byte {
                case 0x5C: "£"
                case 0x5E: "↑"
                case 0x5F: "←"
                case 0x20...0x5D: Character(UnicodeScalar(byte))
                // The shifted letters.
                case 0xC1...0xDA: Character(UnicodeScalar(byte - 0x80))
                case 0xA0: " "
                default: "·"
                }
            })
    }

    /// A file or disk name, which ends at the first shifted space.
    static func name(_ bytes: some Sequence<UInt8>) -> String {
        text(bytes.prefix { $0 != 0xA0 })
    }
}
