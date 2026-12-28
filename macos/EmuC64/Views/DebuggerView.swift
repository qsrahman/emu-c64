import SwiftUI

/// CPU, code, memory, chips and the bus. It shows copies the worker sends and changes nothing
/// itself.
struct DebuggerView: View {
    let debugger: DebuggerModel
    @State private var codeAddress = ""
    @State private var breakpoint = ""
    @State private var when = ""
    @State private var rasterLine = ""
    @State private var editing: Registers?
    @State private var watched = ""
    @State private var watchReads = false
    @State private var watchWrites = true
    @State private var showingLabels = false
    @State private var codeCount = String(DebugRequest.instructions)
    @State private var savingListing = false
    @State private var listingFrom = ""
    @State private var listingTo = ""

    private var emulator: EmulatorController { debugger.emulator }

    var body: some View {
        VStack(spacing: 0) {
            controls.padding(8)
            Divider()
            if let snapshot = emulator.debug {
                registers(snapshot).padding(8)
                Divider()
                HSplitView {
                    code(snapshot).frame(minWidth: 320)
                    TabView {
                        MemoryPane(debugger: debugger, snapshot: snapshot)
                            .tabItem { Text("Memory") }
                        chips(snapshot).tabItem { Text("Chips") }
                        trace(snapshot).tabItem { Text("Trace") }
                    }
                    .frame(minWidth: 540)
                }
            } else {
                ContentUnavailableView(
                    "The machine is off", systemImage: "power",
                    description: Text("Power it on to look inside."))
                    .frame(maxHeight: .infinity)
            }
        }
        .font(.system(.body, design: .monospaced))
        .task { await debugger.open() }
        .onDisappear { Task { await debugger.close() } }
        .fileImporter(isPresented: $showingLabels, allowedContentTypes: [.data, .text]) { result in
            if case .success(let url) = result {
                debugger.loadLabels(from: url)
            }
        }
    }

    private var controls: some View {
        HStack {
            Button(emulator.mode.paused ? "Continue" : "Pause") {
                Task { try? await emulator.setPaused(!emulator.mode.paused) }
            }
            Button("Step") { Task { await debugger.step(.instruction) } }
            Button("Step Over") { Task { await debugger.step(.over) } }
            Button("Step Out") { Task { await debugger.step(.out) } }
                .help("Run until the current subroutine or interrupt handler returns")
            Button("Step Cycle") { Task { await debugger.step(.cycle) } }
            Button("Frame") { Task { await debugger.step(.frame) } }
                .help("Run to the end of the video frame")
            Button("Soft Reset") { Task { try? await emulator.reset() } }
            Spacer()
            Toggle(
                "Bus overlay",
                isOn: Binding(
                    get: { emulator.busOverlay }, set: { emulator.setBusOverlay($0) })
            )
            .help("Tints the picture: red where the VIC-II holds the bus, yellow where the CPU writes")
            Button("Load Labels…") { showingLabels = true }
        }
        .disabled(!emulator.mode.powered)
    }

    private func registers(_ snapshot: DebugSnapshot) -> some View {
        HStack(spacing: 16) {
            Text("PC \(hex(snapshot.pc))")
            Text("A \(hex(snapshot.a))")
            Text("X \(hex(snapshot.x))")
            Text("Y \(hex(snapshot.y))")
            Text("SP \(hex(snapshot.sp))")
            Text("NV-BDIZC \(snapshot.flags)")
            Button("Edit…") {
                editing = Registers(
                    pc: snapshot.pc, a: snapshot.a, x: snapshot.x, y: snapshot.y, sp: snapshot.sp,
                    p: snapshot.p)
            }
            .disabled(!emulator.mode.paused)
            .help("Change the registers while paused; an instruction under way is finished first")
            .popover(
                isPresented: Binding(get: { editing != nil }, set: { if !$0 { editing = nil } })
            ) {
                if let editing {
                    RegisterEditor(registers: editing) { new in
                        self.editing = nil
                        Task { await debugger.setRegisters(new) }
                    }
                }
            }
            Spacer()
            Text("cycle \(snapshot.cycles)").foregroundStyle(.secondary)
        }
        .textSelection(.enabled)
    }

    private func code(_ snapshot: DebugSnapshot) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                TextField("Address", text: $codeAddress)
                    .frame(width: 90)
                    .onSubmit {
                        Task {
                            await debugger.show {
                                $0.codeAddress = DebuggerModel.number(codeAddress)
                            }
                        }
                    }
                Button("Follow PC") {
                    codeAddress = ""
                    Task { await debugger.show { $0.codeAddress = nil } }
                }
                Spacer()
                Button("Save Listing…") {
                    listingFrom = snapshot.code.first.map { String(hex($0.address).dropFirst()) } ?? ""
                    listingTo = snapshot.code.last.map { String(hex($0.address).dropFirst()) } ?? ""
                    savingListing = true
                }
                .popover(isPresented: $savingListing) { listingSheet }
            }
            HStack {
                Picker("Source", selection: codeSource) {
                    Text("As the CPU sees it").tag(false)
                    Text("RAM only").tag(true)
                }
                .labelsHidden()
                .fixedSize()
                .help("The RAM under the ROMs and I/O, or what the CPU reads")
                TextField("Lines", text: $codeCount)
                    .frame(width: 50)
                    .help(
                        "Instructions listed, \(DebugRequest.listingLeast) to \(DebugRequest.listingMost); press Return. Following the PC always lists \(DebugRequest.instructions)"
                    )
                    .onSubmit {
                        let count = min(
                            max(Int(codeCount) ?? DebugRequest.instructions, DebugRequest.listingLeast),
                            DebugRequest.listingMost)
                        codeCount = String(count)
                        Task { await debugger.show { $0.codeCount = count } }
                    }
                Spacer()
                Button {
                    if let last = snapshot.code.last {
                        let next = UInt16(truncatingIfNeeded: Int(last.address) + last.bytes.count)
                        codeAddress = String(hex(next).dropFirst())
                        Task { await debugger.show { $0.codeAddress = next } }
                    }
                } label: {
                    Image(systemName: "chevron.forward")
                }
                .help("List the instructions after the last one shown")
                .accessibilityLabel("Next page")
                .disabled(snapshot.code.isEmpty)
            }
            List(snapshot.code) { instruction in
                line(instruction, isCurrent: instruction.address == snapshot.instructionAddress)
            }
            breakpoints
        }
        .padding(8)
    }

    private var codeSource: Binding<Bool> {
        Binding(
            get: { debugger.request.codeRamView },
            set: { ram in Task { await debugger.show { $0.codeRamView = ram } } })
    }

    /// The range to save, with the listing's own start and end as defaults.
    private var listingSheet: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                TextField("From", text: $listingFrom).frame(width: 70)
                TextField("To", text: $listingTo).frame(width: 70)
            }
            Button("Save…") {
                guard let first = DebuggerModel.number(listingFrom),
                    let last = DebuggerModel.number(listingTo), first <= last
                else { return }
                savingListing = false
                saveListing(from: first, to: last)
            }
            .disabled(
                DebuggerModel.number(listingFrom) == nil || DebuggerModel.number(listingTo) == nil
                    || (DebuggerModel.number(listingFrom) ?? 0) > (DebuggerModel.number(listingTo) ?? 0))
        }
        .padding(12)
    }

    private func line(_ instruction: DebugSnapshot.Instruction, isCurrent: Bool) -> some View {
        let address = instruction.address
        let set = emulator.breakpoints.contains(address)
        let condition = emulator.conditions[address]
        return VStack(alignment: .leading, spacing: 0) {
            if let label = debugger.labels[address] {
                Text("\(label):").foregroundStyle(.secondary)
            }
            HStack(spacing: 8) {
                Button {
                    debugger.toggleBreakpoint(address)
                } label: {
                    Image(systemName: set ? "circle.fill" : "circle")
                        .foregroundStyle(set ? .red : .secondary.opacity(0.4))
                }
                .buttonStyle(.plain)
                .accessibilityLabel("\(set ? "Remove" : "Set") breakpoint at \(hex(address))")
                Text(hex(address))
                Text(instruction.bytes.map { String(hex($0).dropFirst()) }.joined(separator: " "))
                    .foregroundStyle(.secondary)
                    .frame(width: 80, alignment: .leading)
                Text(debugger.named(instruction.text))
                if let condition {
                    Text("if \(condition.text)").foregroundStyle(.red)
                }
                Spacer()
                if let target = DebuggerModel.target(of: instruction.text) {
                    Button {
                        codeAddress = String(hex(target).dropFirst())
                        Task { await debugger.show { $0.codeAddress = target } }
                    } label: {
                        Image(systemName: "arrow.turn.down.right")
                    }
                    .help("List the code at \(hex(target))")
                    .accessibilityLabel("List the code at \(hex(target))")
                }
                Button {
                    codeAddress = ""
                    Task { await debugger.run(to: address) }
                } label: {
                    Image(systemName: "forward.end")
                }
                .help("Run to here")
                .accessibilityLabel("Run to \(hex(address))")
            }
            .buttonStyle(.borderless)
        }
        .listRowBackground(isCurrent ? Color.accentColor.opacity(0.25) : nil)
    }

    private var breakpoints: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack {
                TextField("Breakpoint", text: $breakpoint)
                    .frame(width: 90)
                    .onSubmit(addBreakpoint)
                TextField("When, e.g. A=05", text: $when)
                    .frame(width: 140)
                    .help(
                        "Optional: A, X, Y, SP, P or an address such as $D020, then =, !=, < or >, "
                            + "and a byte"
                    )
                    .onSubmit(addBreakpoint)
                Button("Add", action: addBreakpoint)
                Button("Clear All") { debugger.clearBreakpoints() }
                    .disabled(emulator.breakpoints.isEmpty)
            }
            ScrollView(.horizontal) {
                HStack {
                    ForEach(emulator.breakpoints.sorted(), id: \.self) { address in
                        Button(
                            "\(hex(address))\(emulator.conditions[address].map { " if \($0.text)" } ?? "") ✕"
                        ) { debugger.toggleBreakpoint(address) }
                    }
                }
            }
            events
            watchpoints
            if let message = debugger.message {
                Text(message).foregroundStyle(.secondary)
            }
        }
    }

    private var events: some View {
        HStack {
            Text("Break on")
            Toggle("IRQ", isOn: event(\.irq))
                .help("Stops at the first instruction of the handler, for BRK too")
            Toggle("NMI", isOn: event(\.nmi))
            TextField("Raster line", text: $rasterLine)
                .frame(width: 100)
                .help("A line number in decimal; press Return. Empty for none")
                .onSubmit {
                    var events = emulator.eventBreaks
                    events.rasterLine = UInt16(rasterLine.trimmingCharacters(in: .whitespaces))
                    rasterLine = events.rasterLine.map(String.init) ?? ""
                    emulator.setEventBreaks(events)
                }
                .onAppear { rasterLine = emulator.eventBreaks.rasterLine.map(String.init) ?? "" }
        }
    }

    private func event(_ path: WritableKeyPath<EventBreaks, Bool>) -> Binding<Bool> {
        Binding(
            get: { emulator.eventBreaks[keyPath: path] },
            set: { on in
                var events = emulator.eventBreaks
                events[keyPath: path] = on
                emulator.setEventBreaks(events)
            })
    }

    private var watchpoints: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack {
                TextField("Watch", text: $watched)
                    .frame(width: 90)
                    .help("An address, or a range such as D400-D418")
                    .onSubmit(addWatchpoint)
                Toggle("Read", isOn: $watchReads)
                Toggle("Write", isOn: $watchWrites)
                Button("Add", action: addWatchpoint)
                    .disabled(!watchReads && !watchWrites)
                    .accessibilityLabel("Add watchpoint")
            }
            if !emulator.watchpoints.isEmpty {
                ScrollView(.horizontal) {
                    HStack {
                        ForEach(emulator.watchpoints, id: \.self) { watchpoint in
                            Button("\(watchpoint.title) ✕") {
                                var removed = watchpoint
                                removed.read = false
                                removed.write = false
                                debugger.setWatchpoint(removed)
                            }
                        }
                    }
                }
            }
            if let hit = emulator.status.watchHit {
                Text(hit.text).foregroundStyle(.orange)
            }
        }
    }

    private func addWatchpoint() {
        guard let range = DebuggerModel.range(watched) else { return }
        debugger.setWatchpoint(
            Watchpoint(
                address: range.lowerBound, end: range.count > 1 ? range.upperBound : nil,
                read: watchReads, write: watchWrites))
        watched = ""
    }

    private func addBreakpoint() {
        guard let address = DebuggerModel.number(breakpoint) else { return }
        let condition = BreakCondition.parse(when)
        // A condition that cannot be read stays in its field to be corrected.
        guard condition != nil || when.trimmingCharacters(in: .whitespaces).isEmpty else { return }
        debugger.setBreakpoint(address, when: condition)
        breakpoint = ""
        when = ""
    }

    private func chips(_ snapshot: DebugSnapshot) -> some View {
        ScrollView {
            LazyVGrid(
                columns: [GridItem(.adaptive(minimum: 300), alignment: .topLeading)],
                alignment: .leading, spacing: 12
            ) {
                ForEach(snapshot.chips, id: \.title) { section in
                    GroupBox(section.title) {
                        Grid(alignment: .leading, horizontalSpacing: 12, verticalSpacing: 2) {
                            ForEach(section.rows, id: \.name) { row in
                                GridRow {
                                    Text(row.name).foregroundStyle(.secondary)
                                    Text(row.value)
                                }
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
            }
            .padding(8)
        }
    }

    private func trace(_ snapshot: DebugSnapshot) -> some View {
        VStack(alignment: .leading) {
            HStack {
                Toggle(
                    "Record bus cycles",
                    isOn: Binding(
                        get: { debugger.request.trace },
                        set: { on in Task { await debugger.show { $0.trace = on } } }))
                Spacer()
                Button("Save Trace…", action: saveTrace)
                    .disabled(snapshot.trace.isEmpty)
                    .help("Saves all \(DebugRequest.recordedCycles) recorded cycles")
            }
            ScrollView([.vertical, .horizontal]) {
                Text(snapshot.trace.joined(separator: "\n"))
                    .textSelection(.enabled)
                    .fixedSize()
            }
            .defaultScrollAnchor(.bottomLeading)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
        .padding(8)
    }
}

extension DebuggerView {
    private func saveListing(from first: UInt16, to last: UInt16) {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "Emu C64 listing.txt"
        panel.allowedContentTypes = [.plainText]
        if panel.runModal() == .OK, let url = panel.url {
            let ram = debugger.request.codeRamView
            Task { await debugger.saveListing(from: first, to: last, ramView: ram, url: url) }
        }
    }

    private func saveTrace() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "Emu C64 trace.txt"
        panel.allowedContentTypes = [.plainText]
        if panel.runModal() == .OK, let url = panel.url {
            Task { await debugger.saveTrace(to: url) }
        }
    }
}

private struct MemoryPane: View {
    let debugger: DebuggerModel
    let snapshot: DebugSnapshot
    @State private var address = "0400"
    @State private var search = ""

    var body: some View {
        VStack(alignment: .leading) {
            HStack {
                TextField("Address", text: $address)
                    .frame(width: 80)
                    .onSubmit(go)
                Button("Go", action: go)
                Button("◀") { move(by: -DebugRequest.memoryBytes) }
                    .accessibilityLabel("Previous page")
                Button("▶") { move(by: DebugRequest.memoryBytes) }
                    .accessibilityLabel("Next page")
                Toggle(
                    "RAM only",
                    isOn: Binding(
                        get: { debugger.request.ramView },
                        set: { on in Task { await debugger.show { $0.ramView = on } } }))
            }
            HStack {
                TextField("Bytes, e.g. 4C 00", text: $search)
                    .frame(width: 180)
                    .onSubmit(find)
                Button("Find Next", action: find)
                Spacer()
                if debugger.emulator.mode.paused {
                    Text("Edit a row and press Return to write it").foregroundStyle(.secondary)
                }
            }
            if !debugger.request.ramView,
                (0xD000...0xDFFF).contains(snapshot.memoryAddress)
            {
                Label(
                    "Writing to I/O changes a chip register.",
                    systemImage: "exclamationmark.triangle")
            }
            ScrollView([.vertical, .horizontal]) {
                if debugger.emulator.mode.paused {
                    VStack(alignment: .leading, spacing: 0) {
                        ForEach(
                            Array(stride(from: 0, to: snapshot.memory.count, by: 16)), id: \.self
                        ) { start in
                            MemoryRow(
                                address: snapshot.memoryAddress &+ UInt16(start),
                                bytes: Array(
                                    snapshot.memory[start..<min(start + 16, snapshot.memory.count)]
                                ),
                                write: write)
                        }
                    }
                    .font(.system(.subheadline, design: .monospaced))
                    .fixedSize()
                } else {
                    Text(dump)
                        .font(.system(.subheadline, design: .monospaced))
                        .textSelection(.enabled)
                        .fixedSize()
                }
            }
            .defaultScrollAnchor(.topLeading)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
        .padding(8)
    }

    private var dump: String {
        stride(from: 0, to: snapshot.memory.count, by: 16).map { start in
            let row = snapshot.memory[start..<min(start + 16, snapshot.memory.count)]
            let bytes = row.map { String(hex($0).dropFirst()) }.joined(separator: " ")
            let text = String(row.map { (32..<127).contains($0) ? Character(UnicodeScalar($0)) : "." })
            return "\(hex(snapshot.memoryAddress &+ UInt16(start)))  \(bytes)  \(text)"
        }
        .joined(separator: "\n")
    }

    private func go() {
        guard let target = DebuggerModel.number(address) else { return }
        Task { await debugger.show { $0.memoryAddress = target } }
    }

    private func move(by offset: Int) {
        let target = debugger.request.memoryAddress &+ UInt16(truncatingIfNeeded: offset)
        address = String(hex(target).dropFirst())
        Task { await debugger.show { $0.memoryAddress = target } }
    }

    private func find() {
        let words = search.split(whereSeparator: \.isWhitespace)
        let bytes = words.compactMap { UInt8($0, radix: 16) }
        guard bytes.count == words.count else { return }
        Task {
            await debugger.find(bytes)
            address = String(hex(debugger.request.memoryAddress).dropFirst())
        }
    }

    private func write(_ changes: [(UInt16, UInt8)]) {
        Task {
            for (address, byte) in changes {
                await debugger.write(byte, at: address)
            }
        }
    }
}

/// Sixteen bytes to edit as text. Only those that changed are written: writing to an I/O register
/// does something even with the value it already reads.
private struct MemoryRow: View {
    let address: UInt16
    let bytes: [UInt8]
    let write: ([(UInt16, UInt8)]) -> Void
    @State private var text = ""

    var body: some View {
        HStack(spacing: 8) {
            Text(hex(address))
            TextField("Bytes at \(hex(address))", text: $text)
                .textFieldStyle(.plain)
                .frame(width: 360)
                .onSubmit(submit)
            Text(String(bytes.map { (32..<127).contains($0) ? Character(UnicodeScalar($0)) : "." }))
        }
        .onAppear(perform: reset)
        .onChange(of: bytes) { reset() }
        .onChange(of: address) { reset() }
    }

    private func reset() {
        text = bytes.map { String(hex($0).dropFirst()) }.joined(separator: " ")
    }

    private func submit() {
        let words = text.split(whereSeparator: \.isWhitespace)
        let new = words.compactMap { UInt8($0, radix: 16) }
        // Anything but the same number of bytes is a typing slip: put the row back.
        guard new.count == words.count, new.count == bytes.count else {
            reset()
            return
        }
        write(
            new.indices.filter { new[$0] != bytes[$0] }
                .map { (address &+ UInt16($0), new[$0]) })
    }
}

private struct RegisterEditor: View {
    let registers: Registers
    let apply: (Registers) -> Void
    /// Filled from the start: a popover takes its size from what is there when it opens.
    @State private var fields: [String]
    private static let names = ["PC", "A", "X", "Y", "SP", "P"]

    init(registers: Registers, apply: @escaping (Registers) -> Void) {
        self.registers = registers
        self.apply = apply
        let bytes = [registers.a, registers.x, registers.y, registers.sp, registers.p]
        _fields = State(
            initialValue: [String(hex(registers.pc).dropFirst())]
                + bytes.map { String(hex($0).dropFirst()) })
    }

    var body: some View {
        VStack(alignment: .trailing) {
            Grid {
                ForEach(fields.indices, id: \.self) { index in
                    GridRow {
                        Text(Self.names[index]).fixedSize()
                        TextField(Self.names[index], text: $fields[index])
                            .frame(width: 70)
                            .onSubmit(submit)
                    }
                }
            }
            Button("Apply", action: submit)
        }
        .font(.system(.body, design: .monospaced))
        .padding()
    }

    private func submit() {
        let values = fields.compactMap(DebuggerModel.number)
        guard values.count == Self.names.count, values.dropFirst().allSatisfy({ $0 <= 0xFF }) else {
            return
        }
        apply(
            Registers(
                pc: values[0], a: UInt8(values[1]), x: UInt8(values[2]), y: UInt8(values[3]),
                sp: UInt8(values[4]), p: UInt8(values[5])))
    }
}
