import Foundation
import Observation

/// The debugger window's state: what it looks at, the label names, and its commands. The machine
/// is reached through the controller, as everywhere else.
@MainActor
@Observable
final class DebuggerModel {
    let emulator: EmulatorController
    private(set) var request = DebugRequest()
    private(set) var labels: [UInt16: String] = [:]
    /// The outcome of the last search or label load, or what went wrong.
    private(set) var message: String?
    @ObservationIgnored private var isOpen = false
    @ObservationIgnored private var labelFile: String?
    /// Keeps the breakpoints and the label file for the next launch.
    @ObservationIgnored var persist: (Configuration.Debugger) throws -> Void = { _ in }

    init(emulator: EmulatorController) {
        self.emulator = emulator
    }

    /// What was kept from the last launch. A label file that has gone is said so, and stays
    /// remembered in case it comes back.
    func restore(_ saved: Configuration.Debugger?) {
        emulator.setBreakpoints(
            Set(saved?.breakpoints ?? []),
            conditions: Dictionary(
                (saved?.conditions ?? []).map { ($0.address, $0.condition) },
                uniquingKeysWith: { _, last in last }))
        emulator.setWatchpoints(saved?.watchpoints ?? [])
        labelFile = saved?.labelFile
        if let labelFile {
            readLabels(from: URL(filePath: labelFile))
        }
    }

    func toggleBreakpoint(_ address: UInt16) {
        emulator.setBreakpoints(
            emulator.breakpoints.symmetricDifference([address]), conditions: emulator.conditions)
        save()
    }

    /// Sets a breakpoint, or changes the one there; no condition makes it stop every time.
    func setBreakpoint(_ address: UInt16, when condition: BreakCondition?) {
        var conditions = emulator.conditions
        conditions[address] = condition
        emulator.setBreakpoints(emulator.breakpoints.union([address]), conditions: conditions)
        save()
    }

    func setRegisters(_ registers: Registers) async {
        message = nil
        await perform { try await emulator.setRegisters(registers) }
    }

    func clearBreakpoints() {
        emulator.setBreakpoints([])
        save()
    }

    /// Replaces any watchpoint on the same addresses; with neither reads nor writes, removes it.
    func setWatchpoint(_ new: Watchpoint) {
        var all = emulator.watchpoints.filter { $0.addresses != new.addresses }
        if new.read || new.write {
            all.append(new)
        }
        emulator.setWatchpoints(all.sorted { $0.address < $1.address })
        save()
    }

    /// Writes every recorded bus cycle to the file.
    func saveTrace(to url: URL) async {
        await perform {
            let trace = try await emulator.readTrace()
            try trace.write(to: url, options: .atomic)
            message = "Saved the trace to \(url.lastPathComponent)"
        }
    }

    /// Writes the instructions from the first address to the last, one line each, to the file. The
    /// last line is the one that starts at or before the last address.
    func saveListing(from first: UInt16, to last: UInt16, ramView: Bool, url: URL) async {
        await perform {
            let text = try await listing(from: first, to: last, ramView: ramView)
            try text.write(to: url, atomically: true, encoding: .utf8)
            message = "Saved the listing to \(url.lastPathComponent)"
        }
    }

    /// The text of a range, taken a chunk at a time so that no command to the machine runs long.
    /// A label file loaded puts a label line above an instruction and names in its operand.
    func listing(from first: UInt16, to last: UInt16, ramView: Bool) async throws -> String {
        var lines: [String] = []
        var next = Int(first)
        var finished = false
        while !finished && next <= Int(last) {
            let chunk = try await emulator.disassemble(
                .init(address: UInt16(next), count: DebugRequest.listingMost, ramView: ramView))
            var previous = next - 1
            for instruction in chunk {
                let address = Int(instruction.address)
                // Past the end of the range, or the listing has wrapped around from $FFFF.
                if address > Int(last) || address <= previous {
                    finished = true
                    break
                }
                lines.append(contentsOf: listingLines(instruction))
                previous = address
                next = address + instruction.bytes.count
            }
            if chunk.isEmpty { break }
        }
        return lines.map { $0 + "\n" }.joined()
    }

    private func listingLines(_ instruction: DebugSnapshot.Instruction) -> [String] {
        let bytes = instruction.bytes.map { String(hex($0).dropFirst()) }.joined(separator: " ")
        let line =
            String(hex(instruction.address).dropFirst()) + "  "
            + bytes.padding(toLength: 8, withPad: " ", startingAt: 0) + "  "
            + named(instruction.text)
        return labels[instruction.address].map { ["\($0):", line] } ?? [line]
    }

    func run(to address: UInt16) async {
        request.codeAddress = nil
        await watch()
        await perform { try await emulator.run(to: address) }
    }

    private func save() {
        do {
            try persist(
                Configuration.Debugger(
                    breakpoints: emulator.breakpoints.sorted(),
                    watchpoints: emulator.watchpoints,
                    conditions: emulator.conditions.sorted { $0.key < $1.key }.map {
                        .init(address: $0.key, condition: $0.value)
                    },
                    labelFile: labelFile))
        } catch {
            message = error.localizedDescription
        }
    }

    func open() async {
        isOpen = true
        await watch()
    }

    func close() async {
        isOpen = false
        await watch()
    }

    private func watch() async {
        await perform { try await emulator.watch(isOpen ? request : nil) }
    }

    /// Changes what is looked at, at once.
    func show(_ change: (inout DebugRequest) -> Void) async {
        change(&request)
        await watch()
    }

    func step(_ kind: StepKind) async {
        // A listing left elsewhere would hide where the step went.
        request.codeAddress = nil
        await watch()
        await perform { try await emulator.step(kind) }
    }

    func write(_ value: UInt8, at address: UInt16) async {
        await perform {
            try await emulator.writeMemory(value, at: address, ramView: request.ramView)
        }
    }

    /// Looks for the bytes from just after the address shown, wrapping around, and shows them.
    func find(_ bytes: [UInt8]) async {
        guard !bytes.isEmpty else { return }
        await perform {
            let memory = [UInt8](try await emulator.readMemory(ramView: request.ramView))
            let start = Int(request.memoryAddress) + 1
            let found = (0..<memory.count).lazy.map { (start + $0) % memory.count }.first { at in
                bytes.indices.allSatisfy { memory[(at + $0) % memory.count] == bytes[$0] }
            }
            guard let found else {
                message = "Not found"
                return
            }
            message = "Found at \(hex(UInt16(found)))"
            request.memoryAddress = UInt16(found)
            try await emulator.watch(isOpen ? request : nil)
        }
    }

    func loadLabels(from url: URL) {
        if readLabels(from: url) {
            labelFile = url.path
            save()
        }
    }

    /// Names for this run only: unlike `loadLabels`, the file is not kept for the next launch.
    func useLabels(from url: URL) -> Bool {
        readLabels(from: url)
    }

    @discardableResult
    private func readLabels(from url: URL) -> Bool {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        do {
            let handle = try FileHandle(forReadingFrom: url)
            defer { try? handle.close() }
            let data = try handle.read(upToCount: LabelFile.largest) ?? Data()
            labels = LabelFile.parse(String(decoding: data, as: UTF8.self))
            message = "\(labels.count) labels from \(url.lastPathComponent)"
            return true
        } catch {
            message = "Could not read the labels: \(error.localizedDescription)"
            return false
        }
    }

    /// An instruction's text with any address that has a name replaced by it.
    func named(_ text: String) -> String {
        guard let dollar = text.firstIndex(of: "$"), !text.contains("#") else { return text }
        let digits = text[text.index(after: dollar)...].prefix(while: \.isHexDigit)
        guard let address = UInt16(digits, radix: 16), let name = labels[address] else {
            return text
        }
        return text.replacingCharacters(in: dollar..<digits.endIndex, with: name)
    }

    /// Where a jump, call or branch goes, from its text; nil for anything else, including a jump
    /// through a pointer.
    static func target(of text: String) -> UInt16? {
        let words = text.split(separator: " ")
        let jumps: Set<Substring> = [
            "JMP", "JSR", "BCC", "BCS", "BEQ", "BMI", "BNE", "BPL", "BVC", "BVS",
        ]
        guard words.count == 2, jumps.contains(words[0]), words[1].hasPrefix("$") else {
            return nil
        }
        return UInt16(words[1].dropFirst(), radix: 16)
    }

    /// Reads a hexadecimal number, with or without its `$`.
    static func number(_ text: String) -> UInt16? {
        let trimmed = text.trimmingCharacters(in: .whitespaces)
        return UInt16(trimmed.hasPrefix("$") ? String(trimmed.dropFirst()) : trimmed, radix: 16)
    }

    /// "D020", or a range such as "D400-D418".
    static func range(_ text: String) -> ClosedRange<UInt16>? {
        let parts = text.split(separator: "-", omittingEmptySubsequences: false).map {
            number(String($0))
        }
        guard parts.count <= 2, let first = parts[0], let last = parts[parts.count - 1],
            first <= last
        else { return nil }
        return first...last
    }

    private func perform(_ action: () async throws -> Void) async {
        do {
            try await action()
        } catch {
            message = error.localizedDescription
        }
    }
}
