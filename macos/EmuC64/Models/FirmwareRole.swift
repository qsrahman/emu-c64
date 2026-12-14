/// The firmware images the machine can use.
enum FirmwareRole: CaseIterable, Sendable {
    case basic, kernal, chargen, drive1541

    var title: String {
        switch self {
        case .basic: "BASIC"
        case .kernal: "KERNAL"
        case .chargen: "Character generator"
        case .drive1541: "1541 drive"
        }
    }

    /// nil when the size depends on a drive ROM profile, which arrives with Phase 9.
    var expectedSize: Int? {
        switch self {
        case .basic, .kernal: 8192
        case .chargen: 4096
        case .drive1541: nil
        }
    }

    /// Needed to power on.
    var isRequired: Bool { self != .drive1541 }

    /// Relative to the ROM directory.
    var defaultRelativePath: String {
        switch self {
        case .basic: "c64/basic.rom"
        case .kernal: "c64/kernal.rom"
        case .chargen: "c64/chargen.rom"
        case .drive1541: "drive1541/1541.rom"
        }
    }
}
