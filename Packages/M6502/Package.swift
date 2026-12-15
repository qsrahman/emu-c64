// swift-tools-version:5.9
import PackageDescription

// Compiles the same sources as the m6502 target in CMakeLists.txt: every .c file under
// Sources/M6502. The target is not called M6502 because SwiftPM would then take m6502.h, which
// differs from that name only in case, for the module's umbrella header. Do not add `sources:` or `exclude:`; scripts/validate-build-configs.sh checks
// that the two builds stay equivalent.
let package = Package(
    name: "M6502",
    platforms: [.macOS(.v14)],
    products: [
        .library(name: "M6502", targets: ["M6502Core"])
    ],
    targets: [
        .target(name: "M6502Core", path: "Sources/M6502")
    ],
    cLanguageStandard: .c17
)
