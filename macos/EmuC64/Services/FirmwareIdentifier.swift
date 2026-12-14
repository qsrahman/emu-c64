import Foundation

/// Guesses which role a dropped file fills, from its size and, for the two 8 KiB images, the
/// "CBMBASIC" text near the start of BASIC.
enum FirmwareIdentifier {
    static func role(of url: URL) -> FirmwareRole? {
        let file = url.resolvingSymlinksInPath()
        guard let attributes = try? FileManager.default.attributesOfItem(atPath: file.path),
            attributes[.type] as? FileAttributeType == .typeRegular,
            let size = attributes[.size] as? Int, [4096, 8192, 16384].contains(size),
            let bytes = try? Data(contentsOf: file), bytes.count == size
        else { return nil }
        let isBASIC = bytes.prefix(16).range(of: Data("CBMBASIC".utf8)) != nil
        switch size {
        case 4096: return .chargen
        case 8192: return isBASIC ? .basic : .kernal
        // A 16 KiB file is drive firmware, unless it is BASIC and KERNAL joined.
        default: return isBASIC ? nil : .drive1541
        }
    }
}
