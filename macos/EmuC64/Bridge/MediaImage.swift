import C64Core
import Foundation

/// A disk or archive whose files can be listed and picked. The core has its own copy of the bytes,
/// and nothing changes them.
protocol MediaImage: AnyObject {
    /// The line at the head of the listing.
    var title: String { get }
    /// The line at its foot.
    var summary: String { get }
    var isDamaged: Bool { get }
    var files: [MediaFile] { get }
    /// The file as stored; for a program, a PRG image.
    func read(_ file: MediaFile) throws -> Data
}

/// One file in a disk's or an archive's directory.
struct MediaFile: Identifiable, Equatable {
    enum Kind: String {
        case del = "DEL"
        case seq = "SEQ"
        case prg = "PRG"
        case usr = "USR"
        case rel = "REL"
        case unknown = "???"
    }

    /// Its place in the directory.
    let id: Int
    let name: String
    let kind: Kind
    let blocks: Int
    /// A file never closed is listed with "*" and a locked one with "<".
    let isClosed: Bool
    let isLocked: Bool

    var typeText: String { (isClosed ? "" : "*") + kind.rawValue + (isLocked ? "<" : "") }
}

/// A D64 image held by the core, which has its own copy of the bytes. Never changes.
final class Disk: MediaImage {
    /// The largest image the core accepts: 42 tracks, 802 sectors, with their error codes.
    static let largestImage = 802 * 256 + 802

    let title: String
    let summary: String
    /// The directory could not be followed to its end.
    let isDamaged: Bool
    let files: [MediaFile]
    private let handle: OpaquePointer

    init(_ data: Data) throws {
        var opened: OpaquePointer?
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_disk_open($0.baseAddress, $0.count, &opened, &error)
        }
        guard result == C64_RESULT_OK, let opened else { throw CoreError(error) }
        handle = opened

        var info = C64DiskInfo()
        c64_disk_get_info(opened, &info)
        let name = withUnsafeBytes(of: info.name) { PETSCII.name($0) }
        let id = withUnsafeBytes(of: info.id) { PETSCII.text($0) }
        title = "\"\(name)\" \(id)"
        summary = "\(info.blocks_free) blocks free"
        isDamaged = info.directory_broken
        files = (0..<info.file_count).compactMap { index in
            var entry = C64DiskEntry()
            guard c64_disk_get_entry(opened, index, &entry) else { return nil }
            let kind: MediaFile.Kind =
                switch entry.type {
                case C64_FILE_DEL: .del
                case C64_FILE_SEQ: .seq
                case C64_FILE_PRG: .prg
                case C64_FILE_USR: .usr
                case C64_FILE_REL: .rel
                default: .unknown
                }
            return MediaFile(
                id: Int(index), name: withUnsafeBytes(of: entry.name) { PETSCII.name($0) },
                kind: kind, blocks: Int(entry.blocks), isClosed: entry.closed,
                isLocked: entry.locked)
        }
    }

    deinit {
        c64_disk_close(handle)
    }

    func read(_ file: MediaFile) throws -> Data {
        var length = 0
        var error = C64Error()
        let index = UInt32(file.id)
        guard c64_disk_read_file(handle, index, nil, 0, &length, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
        var data = Data(count: length)
        let result = data.withUnsafeMutableBytes {
            c64_disk_read_file(handle, index, $0.baseAddress, $0.count, &length, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return data
    }
}

/// A T64 archive.
final class TapeArchive: MediaImage {
    static let largestImage = Int(C64_T64_MAX_SIZE)

    let title: String
    let summary: String
    let isDamaged = false
    let files: [MediaFile]
    private let handle: OpaquePointer

    init(_ data: Data) throws {
        var opened: OpaquePointer?
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_t64_open($0.baseAddress, $0.count, &opened, &error)
        }
        guard result == C64_RESULT_OK, let opened else { throw CoreError(error) }
        handle = opened

        var info = C64T64Info()
        c64_t64_get_info(opened, &info)
        title = "\"\(withUnsafeBytes(of: info.name) { Self.name($0) })\""
        summary = info.file_count == 1 ? "1 file" : "\(info.file_count) files"
        files = (0..<info.file_count).compactMap { index in
            var entry = C64T64Entry()
            guard c64_t64_get_entry(opened, index, &entry) else { return nil }
            // Sized as a disk would list it, 254 bytes to a block with the load address.
            return MediaFile(
                id: Int(index), name: withUnsafeBytes(of: entry.name) { Self.name($0) },
                kind: .prg, blocks: (entry.length + 2 + 253) / 254, isClosed: true,
                isLocked: false)
        }
    }

    deinit {
        c64_t64_close(handle)
    }

    func read(_ file: MediaFile) throws -> Data {
        var length = 0
        var error = C64Error()
        let index = UInt32(file.id)
        guard c64_t64_read_file(handle, index, nil, 0, &length, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
        var data = Data(count: length)
        let result = data.withUnsafeMutableBytes {
            c64_t64_read_file(handle, index, $0.baseAddress, $0.count, &length, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return data
    }

    /// T64 names are padded with spaces, or by some tools with shifted spaces.
    private static func name(_ bytes: some Collection<UInt8>) -> String {
        PETSCII.name(bytes).trimmingCharacters(in: .whitespaces)
    }
}

/// A P00 is a PRG behind a header.
enum P00 {
    static let headerSize = Int(C64_P00_HEADER_SIZE)

    static func program(in data: Data) throws -> Data {
        var error = C64Error()
        let result = data.withUnsafeBytes {
            c64_p00_inspect($0.baseAddress, $0.count, nil, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return Data(data.dropFirst(headerSize))
    }
}
