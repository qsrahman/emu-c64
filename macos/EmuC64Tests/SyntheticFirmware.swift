import Foundation

@testable import EmuC64

/// Stand-in ROMs: a KERNAL whose reset vector points at a jump-to-self. No real firmware.
enum SyntheticFirmware {
    static func bytes(for role: FirmwareRole) -> Data {
        var bytes = Data(repeating: 0xEA, count: role.expectedSize ?? 16384)
        if role == .kernal {
            // As a KERNAL and BASIC would: empty the key buffer (LDA #0; STA $C6) and report
            // direct mode (LDA #$80; STA $9D); then JMP to itself.
            bytes.replaceSubrange(
                0..<11,
                with: [0xA9, 0x00, 0x85, 0xC6, 0xA9, 0x80, 0x85, 0x9D, 0x4C, 0x08, 0xE0])
            bytes.replaceSubrange(0x1FFC..<0x1FFE, with: [0x00, 0xE0])
        }
        return bytes
    }

    static var images: [FirmwareImage] {
        FirmwareRole.allCases.filter(\.isRequired).map {
            FirmwareImage(role: $0, bytes: bytes(for: $0), sha256: Data(repeating: 1, count: 32))
        }
    }
}
