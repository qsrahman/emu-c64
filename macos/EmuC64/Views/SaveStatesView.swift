import SwiftUI

/// The save slots: what is in each, with a picture, and what to do with it.
struct SaveStatesView: View {
    let model: AppModel

    var body: some View {
        let powered = model.emulator.mode.powered
        ScrollView {
            LazyVGrid(columns: [GridItem(.adaptive(minimum: 220), spacing: 16, alignment: .top)], spacing: 16) {
                ForEach(StateSlot.all) { slot in
                    SlotView(model: model, slot: slot, entry: model.stateEntries[slot], powered: powered)
                }
            }
            .padding()
        }
        .frame(minWidth: 480, minHeight: 360)
        .onAppear { model.refreshStates() }
    }
}

private struct SlotView: View {
    let model: AppModel
    let slot: StateSlot
    let entry: StateEntry?
    let powered: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(slot == model.currentSlot ? "\(slot.title) (current)" : slot.title)
                .font(.headline)
                .accessibilityAddTraits(.isHeader)
            // The box has its shape whatever it holds, so the cards line up.
            Color.black.opacity(0.85)
                .aspectRatio(384.0 / 272.0, contentMode: .fit)
                .overlay { picture }
                .clipShape(.rect(cornerRadius: 6))
                // What the picture says is in the caption below.
                .accessibilityHidden(true)
            Text(caption).font(.caption).foregroundStyle(.secondary).lineLimit(2)
            HStack {
                Button("Save") { Task { await model.saveState(to: slot) } }
                    .disabled(!powered)
                    .accessibilityLabel("Save to \(slot.title)")
                Button("Load") { Task { await model.loadState(from: slot) } }
                    .disabled(entry?.info == nil)
                    .accessibilityLabel("Load from \(slot.title)")
                Button("Delete", role: .destructive) { model.deleteState(in: slot) }
                    .disabled(entry == nil)
                    .accessibilityLabel("Delete \(slot.title)")
                Menu("More") {
                    Button("Export…") { export() }
                        .disabled(entry == nil)
                    Button("Import…") { importFile() }
                }
                .menuStyle(.borderlessButton)
                .fixedSize()
                .accessibilityLabel("More actions for \(slot.title)")
            }
            .controlSize(.small)
        }
        .frame(maxWidth: .infinity, alignment: .topLeading)
        // A state file dropped on a slot goes into it.
        .dropDestination(for: URL.self) { urls, _ in
            guard let url = urls.first, url.pathExtension == StateStore.fileExtension else {
                return false
            }
            model.importState(from: url, to: slot)
            return true
        }
    }

    private func export() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "Emu C64 \(slot.title).\(StateStore.fileExtension)"
        panel.allowedContentTypes = [.init(filenameExtension: StateStore.fileExtension)].compactMap(\.self)
        if panel.runModal() == .OK, let url = panel.url {
            model.exportState(from: slot, to: url)
        }
    }

    private func importFile() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.init(filenameExtension: StateStore.fileExtension)].compactMap(\.self)
        if panel.runModal() == .OK, let url = panel.url {
            model.importState(from: url, to: slot)
        }
    }

    @ViewBuilder private var picture: some View {
        if let info = entry?.info, let data = info.thumbnail, let image = NSImage(data: data) {
            // The stored pixels are the VIC-II's, which are not square.
            let width = image.size.width * DisplayGeometry.pixelAspect(isNTSC: info.model.isNTSC)
            Image(nsImage: image)
                .resizable()
                .interpolation(.none)
                .aspectRatio(width / image.size.height, contentMode: .fit)
        } else {
            Text(entry == nil ? "Empty" : "No picture")
                .foregroundStyle(.secondary)
        }
    }

    private var caption: String {
        guard let entry else { return "Empty" }
        if let problem = entry.problem { return "Unusable: \(problem)" }
        let date = entry.date.formatted(date: .abbreviated, time: .shortened)
        guard let info = entry.info else { return date }
        let seconds = Double(info.cycles) / (info.model.isNTSC ? 1_022_727 : 985_248)
        return "\(date) · \(info.model.isNTSC ? "NTSC" : "PAL") · \(Int(seconds)) s in"
    }
}
