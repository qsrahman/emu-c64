/// The firmware images the machine can use. Loading and validation arrive in Phase 2.
enum FirmwareRole: CaseIterable {
    case basic, kernal, chargen, drive1541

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
