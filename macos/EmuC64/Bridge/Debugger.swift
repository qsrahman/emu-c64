import C64Core
import Foundation

/// What the debugger window asks to see.
struct DebugRequest: Equatable, Sendable {
    /// Where the listing starts; nil follows the program counter.
    var codeAddress: UInt16?
    var memoryAddress: UInt16 = 0x0400
    /// The RAM under the ROMs and I/O, rather than what the CPU sees.
    var ramView = false
    var trace = false
    /// How many instructions the listing shows once it is moved off the program counter, and
    /// whether it reads the RAM under the ROMs. Following the PC always lists `instructions`.
    var codeCount = DebugRequest.instructions
    var codeRamView = false

    /// What a listing is made from.
    struct Listing: Equatable, Sendable {
        let address: UInt16
        let count: Int
        let ramView: Bool
    }

    /// Bytes shown at a time, and instructions and cycles listed.
    static let memoryBytes = 256
    static let instructions = 40
    static let listingLeast = 10
    static let listingMost = 500
    static let traceCycles = 256
    /// All the machine keeps, for saving to a file.
    static let recordedCycles = 4096
}

enum StepKind: Sendable {
    case instruction, over, out, cycle, frame
}

/// What must hold for a breakpoint to stop.
struct BreakCondition: Codable, Hashable, Sendable {
    enum Source: String, Codable, Sendable, CaseIterable {
        case a = "A", x = "X", y = "Y", sp = "SP", p = "P", memory
    }

    enum Comparison: String, Codable, Sendable, CaseIterable {
        case notEqual = "!=", equal = "=", less = "<", greater = ">"
    }

    var source: Source
    var comparison: Comparison
    /// The byte looked at, for `memory`.
    var address: UInt16 = 0
    var value: UInt8

    var text: String {
        let subject = source == .memory ? hex(address) : source.rawValue
        return "\(subject)\(comparison.rawValue)\(hex(value))"
    }

    /// "A=05", "X!=$10", "Y<80" or "$D020=0E": a register, or an address with its `$`, then a
    /// comparison and a hexadecimal byte.
    static func parse(_ text: String) -> Self? {
        let compact = text.filter { !$0.isWhitespace }.uppercased()
        // "!=" before "=", which it contains.
        for comparison in Comparison.allCases {
            guard let found = compact.range(of: comparison.rawValue) else { continue }
            let subject = String(compact[..<found.lowerBound])
            var digits = compact[found.upperBound...]
            if digits.hasPrefix("$") { digits = digits.dropFirst() }
            guard let value = UInt8(digits, radix: 16) else { return nil }
            if subject.hasPrefix("$") {
                guard let address = UInt16(subject.dropFirst(), radix: 16) else { return nil }
                return Self(source: .memory, comparison: comparison, address: address, value: value)
            }
            guard let source = Source(rawValue: subject) else { return nil }
            return Self(source: source, comparison: comparison, value: value)
        }
        return nil
    }
}

/// Stops that are not at an address.
struct EventBreaks: Equatable, Sendable {
    var irq = false
    var nmi = false
    var rasterLine: UInt16?
}

/// The CPU's registers, as the debugger sets them.
struct Registers: Equatable, Sendable {
    var pc: UInt16
    var a: UInt8
    var x: UInt8
    var y: UInt8
    var sp: UInt8
    var p: UInt8
}

/// Stop after an instruction that reads or writes the address, or any in a range.
struct Watchpoint: Codable, Hashable, Sendable {
    var address: UInt16
    /// The last address of a range; nil for one address.
    var end: UInt16?
    var read: Bool
    var write: Bool

    var addresses: ClosedRange<UInt16> { address...max(address, end ?? address) }

    /// "$D020 RW" or "$D400-$D418 W".
    var title: String {
        let range = addresses.count > 1 ? "-\(hex(addresses.upperBound))" : ""
        return "\(hex(address))\(range) \(read ? "R" : "")\(write ? "W" : "")"
    }
}

/// The access a watchpoint caught.
struct WatchHit: Equatable, Sendable {
    let address: UInt16
    let value: UInt8
    let write: Bool
    let instructionAddress: UInt16

    var text: String {
        "\(hex(instructionAddress)) \(write ? "wrote" : "read") \(hex(value)) "
            + "\(write ? "to" : "from") \(hex(address))"
    }
}

/// Why a run returned before doing all it was asked.
enum DebugStop: Equatable, Sendable {
    /// A breakpoint, or the end of a step over or a run to an address.
    case arrived
    case watch(WatchHit)
}

/// Copies of what the machine holds, for showing. Nothing in it refers back to the machine.
struct DebugSnapshot: Equatable, Sendable {
    struct Instruction: Equatable, Sendable, Identifiable {
        var id: UInt16 { address }
        let address: UInt16
        let bytes: [UInt8]
        let text: String
    }

    struct Row: Equatable, Sendable {
        let name: String
        let value: String
    }

    struct Section: Equatable, Sendable {
        let title: String
        let rows: [Row]
    }

    var pc: UInt16 = 0
    /// Where the instruction under way, or the next one, starts.
    var instructionAddress: UInt16 = 0
    var a: UInt8 = 0
    var x: UInt8 = 0
    var y: UInt8 = 0
    var sp: UInt8 = 0
    var p: UInt8 = 0
    var cycles: UInt64 = 0
    var code: [Instruction] = []
    var memoryAddress: UInt16 = 0
    var memory: [UInt8] = []
    var chips: [Section] = []
    /// Oldest first; empty unless asked for.
    var trace: [String] = []

    /// "N V - B D I Z C" with a letter for each flag that is set.
    var flags: String {
        String(
            zip("NV-BDIZC", (0..<8).reversed()).map { letter, bit in
                p & (1 << bit) != 0 ? letter : "·"
            })
    }
}

extension BreakCondition {
    fileprivate var core: C64Condition {
        let sources: [Source: C64ConditionSource] = [
            .a: C64_IF_A, .x: C64_IF_X, .y: C64_IF_Y, .sp: C64_IF_SP, .p: C64_IF_P,
            .memory: C64_IF_MEMORY,
        ]
        let comparisons: [Comparison: C64Comparison] = [
            .equal: C64_EQUAL, .notEqual: C64_NOT_EQUAL, .less: C64_LESS, .greater: C64_GREATER,
        ]
        return C64Condition(
            source: sources[source] ?? C64_IF_ALWAYS,
            comparison: comparisons[comparison] ?? C64_EQUAL, address: address, value: value)
    }
}

/// `$` and as many digits as the value's type has.
func hex<T: FixedWidthInteger>(_ value: T) -> String {
    let digits = String(value, radix: 16, uppercase: true)
    return "$" + String(repeating: "0", count: max(0, T.bitWidth / 4 - digits.count)) + digits
}

extension Machine {
    func setBreakpoints(_ addresses: Set<UInt16>, conditions: [UInt16: BreakCondition]) {
        c64_machine_clear_breakpoints(handle)
        for address in addresses {
            c64_machine_set_breakpoint(handle, address, true)
            if let condition = conditions[address] {
                var core = condition.core
                _ = c64_machine_set_breakpoint_condition(handle, address, &core)
            }
        }
    }

    func setEventBreaks(_ events: EventBreaks) {
        c64_machine_set_event_breaks(
            handle,
            (events.irq ? UInt32(C64_BREAK_IRQ) : 0) | (events.nmi ? UInt32(C64_BREAK_NMI) : 0),
            events.rasterLine.map { Int32($0) } ?? -1)
    }

    /// `runDebug` then stops after the current routine returns.
    func beginStepOut() -> Bool { c64_machine_begin_step_out(handle) }

    func setRegisters(_ registers: Registers) throws {
        var error = C64Error()
        guard
            c64_machine_set_registers(
                handle, registers.a, registers.x, registers.y, registers.sp, registers.p, &error)
                == C64_RESULT_OK
        else { throw CoreError(error) }
        var state = C64DebugState()
        c64_machine_get_debug_state(handle, &state)
        // Jumping drops a step over or out, so only when the address is new.
        if state.cpu.pc != registers.pc {
            guard c64_machine_jump(handle, registers.pc, &error) == C64_RESULT_OK else {
                throw CoreError(error)
            }
        }
    }

    func setCapture(trace: Bool, overlay: Bool) {
        c64_machine_set_debug_capture(
            handle,
            (trace ? UInt32(C64_CAPTURE_TRACE) : 0) | (overlay ? UInt32(C64_CAPTURE_OVERLAY) : 0))
    }

    func setWatchpoints(_ watchpoints: [Watchpoint]) {
        c64_machine_clear_watchpoints(handle)
        // Ranges may overlap, and the core keeps one setting for each address.
        var access: [UInt16: UInt32] = [:]
        for watchpoint in watchpoints {
            let bits =
                (watchpoint.read ? UInt32(C64_WATCH_READ) : 0)
                | (watchpoint.write ? UInt32(C64_WATCH_WRITE) : 0)
            for address in watchpoint.addresses {
                access[address, default: 0] |= bits
            }
        }
        for (address, bits) in access {
            c64_machine_set_watchpoint(handle, address, bits)
        }
    }

    /// Runs, stopping early for the debugger; nil if it did not.
    func runDebug(cycles: UInt64) throws -> DebugStop? {
        var stop = C64_STOP_NONE
        var error = C64Error()
        guard c64_machine_run_debug(handle, cycles, &stop, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
        return debugStop(stop)
    }

    /// Runs to the end of a video frame, or stops early as `runDebug` does.
    func runFrame() throws -> DebugStop? {
        var stop = C64_STOP_NONE
        var error = C64Error()
        guard c64_machine_run_frame(handle, &stop, &error) == C64_RESULT_OK else {
            throw CoreError(error)
        }
        return debugStop(stop)
    }

    private func debugStop(_ stop: C64Stop) -> DebugStop? {
        if stop == C64_STOP_NONE { return nil }
        guard stop == C64_STOP_WATCHPOINT else { return .arrived }
        var hit = C64WatchHit()
        c64_machine_get_watch_hit(handle, &hit)
        return .watch(
            WatchHit(
                address: hit.address, value: hit.value, write: hit.write,
                instructionAddress: hit.instruction_address))
    }

    func step() throws {
        var error = C64Error()
        guard c64_machine_step(handle, &error) == C64_RESULT_OK else { throw CoreError(error) }
    }

    /// True if there is a subroutine to run through; `runDebug` then stops after it.
    func beginStepOver() -> Bool { c64_machine_begin_step_over(handle) }

    /// `runDebug` then stops on arrival at the address.
    func run(to address: UInt16) { c64_machine_run_to(handle, address) }

    func cancelStepOver() { c64_machine_cancel_step_over(handle) }

    func write(_ value: UInt8, at address: UInt16, ramView: Bool) {
        c64_machine_write_memory(handle, ramView ? C64_VIEW_RAM : C64_VIEW_CPU, address, value)
    }

    func read(at address: UInt16, count: Int, ramView: Bool) -> [UInt8] {
        var bytes = [UInt8](repeating: 0, count: count)
        bytes.withUnsafeMutableBufferPointer {
            c64_machine_read_memory(
                handle, ramView ? C64_VIEW_RAM : C64_VIEW_CPU, address, $0.baseAddress, $0.count)
        }
        return bytes
    }

    /// The instructions from an address on, in the CPU's view or the RAM's.
    func disassemble(_ listing: DebugRequest.Listing) -> [DebugSnapshot.Instruction] {
        var instructions = [C64Instruction](repeating: C64Instruction(), count: listing.count)
        instructions.withUnsafeMutableBufferPointer {
            c64_machine_disassemble(
                handle, listing.ramView ? C64_VIEW_RAM : C64_VIEW_CPU, listing.address,
                $0.baseAddress, $0.count)
        }
        // The listing ends at $FFFF: what the C side lists after the wrap is not a continuation,
        // and would repeat addresses, which identify the lines.
        let end = instructions.indices.first { $0 > 0 && instructions[$0].address <= instructions[$0 - 1].address }
        return instructions.prefix(end ?? instructions.count).map { instruction in
            let bytes = withUnsafeBytes(of: instruction.bytes) {
                Array($0.prefix(Int(instruction.length)))
            }
            let text = withUnsafeBytes(of: instruction.text) {
                String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self)
            }
            return .init(address: instruction.address, bytes: bytes, text: text)
        }
    }

    func debugSnapshot(_ request: DebugRequest) -> DebugSnapshot {
        var state = C64DebugState()
        c64_machine_get_debug_state(handle, &state)
        var snapshot = DebugSnapshot(
            pc: state.cpu.pc, instructionAddress: state.cpu.instruction_address, a: state.cpu.a, x: state.cpu.x, y: state.cpu.y, sp: state.cpu.sp,
            p: state.cpu.p, cycles: state.cycles)

        let wanted = DebugRequest.Listing(
            address: request.codeAddress ?? state.cpu.instruction_address,
            count: request.codeAddress == nil
                ? DebugRequest.instructions
                : min(max(request.codeCount, DebugRequest.listingLeast), DebugRequest.listingMost),
            ramView: request.codeRamView)
        // A long listing is made when it is asked for, not ten times a second; the live one is.
        if wanted.count > DebugRequest.instructions, let kept = keptListing, kept.request == wanted {
            snapshot.code = kept.lines
        } else {
            snapshot.code = disassemble(wanted)
            keptListing = wanted.count > DebugRequest.instructions ? (wanted, snapshot.code) : nil
        }

        snapshot.memoryAddress = request.memoryAddress
        snapshot.memory = read(
            at: request.memoryAddress, count: DebugRequest.memoryBytes, ramView: request.ramView)
        snapshot.chips = Self.sections(state)
        if request.trace {
            snapshot.trace = traceLines(DebugRequest.traceCycles)
        }
        return snapshot
    }

    /// The most recent recorded cycles, oldest first, a line each.
    func traceLines(_ most: Int) -> [String] {
        var trace = [C64CycleTrace](repeating: C64CycleTrace(), count: most)
        let count = trace.withUnsafeMutableBufferPointer {
            c64_machine_read_trace(handle, $0.baseAddress, $0.count)
        }
        return trace.prefix(count).map { cycle in
            var access = "–"
            if cycle.access == C64_BUS_READ {
                access = "R \(hex(cycle.address)) \(hex(cycle.value))"
            } else if cycle.access == C64_BUS_WRITE {
                access = "W \(hex(cycle.address)) \(hex(cycle.value))"
            }
            let lines = [cycle.ba ? "BA" : nil, cycle.irq ? "IRQ" : nil, cycle.nmi ? "NMI" : nil]
                .compactMap(\.self).joined(separator: " ")
            return
                "\(cycle.cycle)  line \(cycle.raster_line):\(cycle.raster_cycle)  PC \(hex(cycle.pc))  \(access)  \(lines)"
        }
    }

    private static func sections(_ state: C64DebugState) -> [DebugSnapshot.Section] {
        func section(_ title: String, _ rows: [(String, String)]) -> DebugSnapshot.Section {
            .init(title: title, rows: rows.map { .init(name: $0.0, value: $0.1) })
        }
        func yes(_ value: Bool) -> String { value ? "yes" : "no" }

        let bank = state.bank
        let targets = ["RAM", "BASIC", "KERNAL", "CHAR", "I/O", "CART", "open"]
        let pages = withUnsafeBytes(of: bank.pages) { Array($0) }
        let regions: [(String, Int)] = [
            ("$0000-$7FFF", 0), ("$8000-$9FFF", 8), ("$A000-$BFFF", 10), ("$C000-$CFFF", 12),
            ("$D000-$DFFF", 13), ("$E000-$FFFF", 14),
        ]
        var sections = [
            section(
                "Memory map",
                [
                    ("$00 / $01", "\(hex(state.cpu.port_direction)) \(hex(state.cpu.port_data))"),
                    (
                        "LORAM HIRAM CHAREN",
                        [bank.loram, bank.hiram, bank.charen].map { $0 ? "1" : "0" }.joined(
                            separator: " ")
                    ),
                    ("GAME EXROM", "\(bank.game ? 1 : 0) \(bank.exrom ? 1 : 0)"),
                ] + regions.map { ($0.0, targets[Int(pages[$0.1])]) })
        ]

        let vic = state.vic
        let registers = withUnsafeBytes(of: vic.registers) { Array($0) }
        sections.append(
            section(
                "VIC-II",
                [
                    ("Raster line, cycle", "\(vic.line), \(vic.cycle)"),
                    ("Bank", hex(vic.bank)), ("Screen", hex(vic.screen)),
                    ("Characters", hex(vic.charset)), ("Bitmap", hex(vic.bitmap)),
                    ("VC / VCBASE / RC", "\(vic.vc) / \(vic.vc_base) / \(vic.rc)"),
                    ("Sprite DMA", hex(vic.sprite_dma)), ("BA", yes(vic.ba)),
                    ("Bad line", yes(vic.bad_line)), ("Display state", yes(vic.display_state)),
                    ("IRQ", yes(vic.irq)),
                ]))
        sections.append(
            section(
                "VIC-II registers",
                stride(from: 0, to: registers.count, by: 8).map { start in
                    (
                        hex(UInt16(0xD000 + start)),
                        registers[start..<min(start + 8, registers.count)].map {
                            String(hex($0).dropFirst())
                        }.joined(separator: " ")
                    )
                }))

        let cias = withUnsafeBytes(of: state.cia) {
            Array($0.bindMemory(to: C64CiaDebug.self))
        }
        for (index, cia) in cias.enumerated() {
            func clock(_ time: (UInt8, UInt8, UInt8, UInt8)) -> String {
                String(
                    format: "%02X:%02X:%02X.%X", time.3 & 0x7F, time.2, time.1, time.0)
                    + (time.3 & 0x80 != 0 ? " PM" : " AM")
            }
            sections.append(
                section(
                    "CIA \(index + 1)",
                    [
                        ("Port A / B", "\(hex(cia.port_a)) \(hex(cia.port_b))"),
                        ("DDR A / B", "\(hex(cia.ddr_a)) \(hex(cia.ddr_b))"),
                        (
                            "Timer A",
                            "\(hex(cia.timer_a)) of \(hex(cia.latch_a)), CR \(hex(cia.control_a))"
                        ),
                        (
                            "Timer B",
                            "\(hex(cia.timer_b)) of \(hex(cia.latch_b)), CR \(hex(cia.control_b))"
                        ),
                        ("ICR data / mask", "\(hex(cia.flags)) \(hex(cia.mask))"),
                        ("Interrupt", yes(cia.irq)), ("Time of day", clock(cia.time)),
                        ("Alarm", clock(cia.alarm)),
                    ]))
        }

        let voices = withUnsafeBytes(of: state.sid.voices) {
            Array($0.bindMemory(to: C64VoiceDebug.self))
        }
        for (index, voice) in voices.enumerated() {
            let phases = ["attack", "decay/sustain", "release"]
            sections.append(
                section(
                    "SID voice \(index + 1)",
                    [
                        ("Frequency", hex(voice.frequency)),
                        ("Pulse width", hex(voice.pulse_width)),
                        ("Control", hex(voice.control)),
                        ("AD / SR", "\(hex(voice.attack_decay)) \(hex(voice.sustain_release))"),
                        (
                            "Envelope",
                            "\(hex(voice.level)) \(phases[min(Int(voice.phase), 2)])"
                        ),
                    ]))
        }
        sections.append(
            section(
                "SID filter",
                [
                    ("Cutoff", hex(state.sid.cutoff)),
                    ("Resonance, routing", hex(state.sid.routing)),
                    ("Mode, volume", hex(state.sid.mode_volume)),
                ]))
        sections.append(
            section(
                "Serial bus (pulled low by the C64)",
                [
                    ("ATN", yes(state.iec.atn)), ("CLK", yes(state.iec.clock)),
                    ("DATA", yes(state.iec.data)),
                ]))
        return sections
    }
}
