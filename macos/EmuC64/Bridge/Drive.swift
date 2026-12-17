import C64Core
import Foundation

/// What the 1541 is doing, for the interface.
struct DriveStatus: Equatable, Sendable {
    var attached = false
    /// The red activity light; DOS also blinks it for an error.
    var led = false
    var motor = false
    var hasDisk = false
    var writeProtected = false
    /// Written to since it went in or was last saved.
    var modified = false
    /// Under the head, from 1; 0 between tracks.
    var track = 0
    /// The drive's own CPU.
    var pc: UInt16 = 0
    var cycles: UInt64 = 0

    /// The part a menu needs: it changes when the user does something, not as the disk turns.
    var mode: DriveMode {
        DriveMode(attached: attached, hasDisk: hasDisk, writeProtected: writeProtected)
    }
}

struct DriveMode: Equatable, Sendable {
    var attached = false
    var hasDisk = false
    var writeProtected = false
}

enum DriveError: LocalizedError {
    case noDrive

    var errorDescription: String? {
        switch self {
        case .noDrive:
            "There is no disk drive. Turn it on in Settings, under Machine, and power on again."
        }
    }
}

/// An empty, formatted D64.
enum BlankDisk {
    /// `name` is cut to 16 characters; `id` is two.
    static func make(name: String, id: String = "00") throws -> Data {
        var image = Data(count: Int(C64_DISK_BLANK_SIZE))
        var error = C64Error()
        let result = image.withUnsafeMutableBytes {
            c64_disk_create_blank(name, id, $0.baseAddress, $0.count, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return image
    }
}

extension Machine {
    /// Connects a 1541 as device 8. Only while off; needs the drive ROM loaded.
    func attachDrive() throws {
        var error = C64Error()
        guard c64_machine_set_drive_attached(handle, true, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
    }

    var driveStatus: DriveStatus {
        var status = C64DriveStatus()
        c64_machine_get_drive_status(handle, &status)
        return DriveStatus(
            attached: status.attached, led: status.led, motor: status.motor,
            hasDisk: status.disk, writeProtected: status.write_protected,
            modified: status.modified, track: Int(status.track), pc: status.pc,
            cycles: status.cycles)
    }

    /// The core copies the image. A change the drive notices the way a real one does.
    func insertDisk(_ image: Data, writeProtected: Bool) throws {
        var error = C64Error()
        let result = image.withUnsafeBytes {
            c64_machine_insert_disk(handle, $0.baseAddress, $0.count, writeProtected, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
    }

    func ejectDisk() {
        c64_machine_eject_disk(handle)
    }

    func setDiskWriteProtected(_ protected: Bool) {
        c64_machine_set_disk_write_protected(handle, protected)
    }

    /// The disk as a D64, with what the drive has written. Does not change anything.
    func diskImage() throws -> Data {
        var image = Data(count: c64_machine_disk_image_size(handle))
        var written = 0
        var error = C64Error()
        let result = image.withUnsafeMutableBytes {
            c64_machine_read_disk_image(handle, $0.baseAddress, $0.count, &written, &error)
        }
        guard result == C64_RESULT_OK else { throw CoreError(error) }
        return image.prefix(written)
    }

    /// The image has been saved: the disk counts as unmodified.
    func commitDisk() {
        c64_machine_commit_disk(handle)
    }
}
