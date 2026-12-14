import C64Core

/// Narrow wrapper over the C API's identification calls.
struct CoreInfo: Equatable, Sendable {
    let version: String
    let apiVersion: UInt32
    let cStandard: Int

    static func current() -> CoreInfo {
        CoreInfo(
            // The C string is static and owned by the library.
            version: String(cString: c64_core_version_string()),
            apiVersion: c64_core_api_version(),
            cStandard: Int(c64_core_c_standard()))
    }
}
