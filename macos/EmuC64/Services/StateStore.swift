import Foundation

/// A place a state is kept in: the quick slot, or one of the numbered ones.
struct StateSlot: Hashable, Identifiable, Sendable {
    static let quick = StateSlot(id: "quick", title: "Quick Save")
    static let numbered = (1...8).map { StateSlot(id: "slot-\($0)", title: "Slot \($0)") }
    static let all = [quick] + numbered

    let id: String
    let title: String
}

/// What is in a slot.
struct StateEntry: Equatable, Sendable {
    let slot: StateSlot
    let date: Date
    /// nil if the file could not be understood; `problem` says why.
    let info: StateInfo?
    let problem: String?
}

/// The `states` folder of the data directory. The files are the core's save states as they are.
///
/// File access happens here, on the caller's thread: never on the emulator's.
struct StateStore {
    static let fileExtension = "c64state"
    /// More than any state the core writes: 64 KiB of RAM, the chips and a picture of up to 1 MiB.
    static let largestFile = 2 << 20

    let directory: URL

    func url(for slot: StateSlot) -> URL {
        directory.appending(path: "\(slot.id).\(Self.fileExtension)")
    }

    /// Replaces the slot's file as a whole, or not at all.
    func write(_ data: Data, to slot: StateSlot) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try data.write(to: url(for: slot), options: .atomic)
    }

    func read(_ slot: StateSlot) throws -> Data {
        try Self.read(url(for: slot))
    }

    /// Reads at most `largestFile` bytes: a longer file is cut, and the core refuses it.
    static func read(_ url: URL) throws -> Data {
        let file = try FileHandle(forReadingFrom: url)
        defer { try? file.close() }
        return try file.read(upToCount: largestFile) ?? Data()
    }

    func delete(_ slot: StateSlot) throws {
        try FileManager.default.removeItem(at: url(for: slot))
    }

    /// nil if the slot is empty.
    func entry(for slot: StateSlot) -> StateEntry? {
        let url = url(for: slot)
        guard
            let date = try? url.resourceValues(forKeys: [.contentModificationDateKey])
                .contentModificationDate
        else { return nil }
        do {
            let info = try StateInfo.inspect(read(slot))
            return StateEntry(slot: slot, date: date, info: info, problem: nil)
        } catch {
            return StateEntry(
                slot: slot, date: date, info: nil, problem: error.localizedDescription)
        }
    }
}
