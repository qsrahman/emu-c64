// swift-tools-version:5.9
import PackageDescription

// Compiles the same sources as the c64_core target in the top-level CMakeLists.txt: every .c file
// under Sources/C64Core. Do not add `sources:` or `exclude:`; scripts/validate-build-configs.sh
// checks that the two builds stay equivalent.
let package = Package(
    name: "C64Core",
    platforms: [.macOS(.v14)],
    products: [
        .library(name: "C64Core", targets: ["C64Core"])
    ],
    dependencies: [
        .package(path: "../M6502")
    ],
    targets: [
        .target(name: "C64Core", dependencies: [.product(name: "M6502", package: "M6502")], cSettings: [.headerSearchPath(".")])
    ],
    cLanguageStandard: .c17
)
