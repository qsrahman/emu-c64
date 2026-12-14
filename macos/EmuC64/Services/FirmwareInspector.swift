import CryptoKit
import Foundation

struct FirmwareReport: Equatable, Sendable {
    enum Status: Equatable, Sendable {
        case missing
        case invalid(String)
        /// The fingerprint matches a known image.
        case valid(revision: String)
        /// The right size, but not a fingerprint this app knows. It is still used.
        case unrecognized
    }

    let role: FirmwareRole
    let url: URL
    let size: Int?
    let sha256: Data?
    let status: Status

    var isUsable: Bool {
        switch status {
        case .valid, .unrecognized: true
        case .missing, .invalid: false
        }
    }
}

/// A usable image, ready to hand to the core.
struct FirmwareImage: Equatable, Sendable {
    let role: FirmwareRole
    let bytes: Data
    let sha256: Data
}

enum FirmwareInspector {
    /// Fingerprints of identified revisions, as hex. Empty until entries can be verified against a
    /// trustworthy source: guessing one would mislabel a user's ROM.
    static let knownRevisions: [String: String] = [:]

    /// No C64 or drive ROM is larger. Checked before reading.
    private static let sizeLimit = 64 * 1024

    /// Reads one image. The size is checked before the contents are read.
    static func inspect(
        _ role: FirmwareRole, at url: URL,
        knownRevisions: [String: String] = knownRevisions
    ) -> (report: FirmwareReport, image: FirmwareImage?) {
        func report(
            _ status: FirmwareReport.Status, size: Int? = nil, sha256: Data? = nil
        ) -> FirmwareReport {
            FirmwareReport(role: role, url: url, size: size, sha256: sha256, status: status)
        }

        let file = url.resolvingSymlinksInPath()
        guard FileManager.default.fileExists(atPath: file.path) else {
            return (report(.missing), nil)
        }
        do {
            let attributes = try FileManager.default.attributesOfItem(atPath: file.path)
            guard attributes[.type] as? FileAttributeType == .typeRegular,
                let size = attributes[.size] as? Int
            else {
                return (report(.invalid("not a regular file")), nil)
            }
            if let expected = role.expectedSize, size != expected {
                return (report(.invalid("must be \(expected) bytes"), size: size), nil)
            }
            guard size > 0, size <= sizeLimit else {
                return (report(.invalid("not a plausible ROM size"), size: size), nil)
            }
            let bytes = try Data(contentsOf: file)
            guard bytes.count == size else {
                return (report(.invalid("changed while being read"), size: bytes.count), nil)
            }
            let sha256 = Data(SHA256.hash(data: bytes))
            let status: FirmwareReport.Status =
                knownRevisions[sha256.hex].map { .valid(revision: $0) } ?? .unrecognized
            return (
                report(status, size: size, sha256: sha256),
                FirmwareImage(role: role, bytes: bytes, sha256: sha256)
            )
        } catch {
            return (report(.invalid(error.localizedDescription)), nil)
        }
    }
}

extension Data {
    var hex: String { map { String(format: "%02x", $0) }.joined() }
}
