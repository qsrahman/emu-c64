import C64Core
import Foundation

/// One file in a disk's directory.
struct DiskFile: Identifiable, Equatable {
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
final class Disk {
    /// The largest image the core accepts: 683 sectors with their error codes.
    static let largestImage = 683 * 256 + 683

    let name: String
    let id: String
    let blocksFree: Int
    /// The directory could not be followed to its end.
    let isDamaged: Bool
    let files: [DiskFile]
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
        name = withUnsafeBytes(of: info.name) { PETSCII.name($0) }
        id = withUnsafeBytes(of: info.id) { PETSCII.text($0) }
        blocksFree = Int(info.blocks_free)
        isDamaged = info.directory_broken
        files = (0..<info.file_count).compactMap { index in
            var entry = C64DiskEntry()
            guard c64_disk_get_entry(opened, index, &entry) else { return nil }
            let kind: DiskFile.Kind =
                switch entry.type {
                case C64_FILE_DEL: .del
                case C64_FILE_SEQ: .seq
                case C64_FILE_PRG: .prg
                case C64_FILE_USR: .usr
                case C64_FILE_REL: .rel
                default: .unknown
                }
            return DiskFile(
                id: Int(index), name: withUnsafeBytes(of: entry.name) { PETSCII.name($0) },
                kind: kind, blocks: Int(entry.blocks), isClosed: entry.closed,
                isLocked: entry.locked)
        }
    }

    deinit {
        c64_disk_close(handle)
    }

    func read(_ file: DiskFile) throws -> Data {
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
