import SwiftUI
import UniformTypeIdentifiers

/// The mounted disk's or archive's directory. Double-clicking a program restarts the machine and
/// loads it.
struct MediaView: View {
    let model: AppModel
    @Environment(\.openWindow) private var openWindow
    @State private var selection: Int?

    var body: some View {
        if let media = model.media {
            VStack(spacing: 0) {
                header(for: media)
                Divider()
                List(media.files, selection: $selection) { file in
                    row(for: file)
                }
                .contextMenu(forSelectionType: Int.self) { ids in
                    Button("Run") { run(ids, on: media) }
                        .disabled(!isProgram(ids, on: media))
                    Button("Save as PRG…") { save(ids, on: media) }
                        .disabled(!isProgram(ids, on: media))
                } primaryAction: { ids in
                    if isProgram(ids, on: media) {
                        run(ids, on: media)
                    }
                }
                Divider()
                footer(for: media)
            }
            .frame(minWidth: 320, minHeight: 300)
            // A selection means nothing in another listing.
            .onChange(of: model.mediaURL) { selection = nil }
            // The drive's writes reach the file once the motor stops, and the modified flag clears.
            .onChange(of: model.emulator.status.drive.modified) { was, now in
                if was && !now { model.reloadMediaFromDrive() }
            }
            .onAppear { model.reloadMediaFromDrive() }
        } else {
            ContentUnavailableView {
                Label("No Media", systemImage: "opticaldiscdrive")
            } description: {
                Text("Open a D64 or T64 file, or drop one on the main window.")
            }
            .frame(minWidth: 320, minHeight: 300)
        }
    }

    private func header(for media: any MediaImage) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(media.title)
                .font(.system(.headline, design: .monospaced))
            Text(model.mediaURL?.lastPathComponent ?? "")
                .font(.caption)
                .foregroundStyle(.secondary)
            if media.isDamaged {
                Label(
                    "The directory is damaged: files may be missing.",
                    systemImage: "exclamationmark.triangle"
                )
                .font(.caption)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(10)
    }

    private func row(for file: MediaFile) -> some View {
        HStack {
            Text("\(file.blocks)")
                .frame(width: 40, alignment: .trailing)
            Text(file.name)
            Spacer()
            Text(file.typeText)
        }
        .font(.system(.body, design: .monospaced))
        .foregroundStyle(file.kind == .prg ? .primary : .secondary)
    }

    private func footer(for media: any MediaImage) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                Text(media.summary)
                Spacer()
                if let url = model.mediaURL, url.pathExtension.lowercased() == "d64",
                    !inDrive
                {
                    Button("Insert in Drive") { Task { await model.insertDisk(url) } }
                        .help("Put this disk in the 1541, so programs can load from it")
                }
                Button("Run") { run(selected, on: media) }
                    .keyboardShortcut(.defaultAction)
                    .disabled(!isProgram(selected, on: media))
                    .help("Restart the machine and load the selected program")
                Button("Eject") { model.ejectMedia() }
            }
            if let state = driveState {
                Label(state, systemImage: "opticaldiscdrive")
                    .font(.caption)
            }
            Text("Double-click a program, or select it and press Return, to run it from here. A program that loads more files "
                + "needs the disk in the drive.")
                .font(.caption)
                .foregroundStyle(.secondary)
        }
        .padding(10)
    }

    private var selected: Set<Int> { selection.map { [$0] } ?? [] }

    /// The mounted file is the disk in the drive.
    private var inDrive: Bool {
        model.mediaURL != nil && model.mediaURL == model.diskURL
            && model.emulator.mode.drive.hasDisk
    }

    /// Which disk the drive holds, and whether it has been changed, or nil with no drive.
    private var driveState: String? {
        let drive = model.emulator.status.drive
        guard drive.attached else { return nil }
        guard drive.hasDisk else { return "The drive is empty." }
        var text = inDrive ? "This disk is in the drive" : "The drive holds another disk"
        if let name = model.diskURL?.lastPathComponent, !inDrive {
            text += ": \(name)"
        }
        if drive.writeProtected { text += ", write protected" }
        return text + "."
    }

    private func isProgram(_ ids: Set<Int>, on media: any MediaImage) -> Bool {
        media.files.contains { ids.contains($0.id) && $0.kind == .prg }
    }

    private func save(_ ids: Set<Int>, on media: any MediaImage) {
        guard let file = media.files.first(where: { ids.contains($0.id) }) else { return }
        let panel = NSSavePanel()
        // A slash would be read as a folder.
        panel.nameFieldStringValue = file.name.replacingOccurrences(of: "/", with: "-") + ".prg"
        panel.allowedContentTypes = [UTType(filenameExtension: "prg")].compactMap(\.self)
        if panel.runModal() == .OK, let url = panel.url {
            model.saveMediaFile(file, to: url)
        }
    }

    private func run(_ ids: Set<Int>, on media: any MediaImage) {
        guard let file = media.files.first(where: { ids.contains($0.id) }) else { return }
        // To the machine's window, which takes the keyboard and shows anything to be said.
        openWindow(id: "main")
        Task { await model.runMediaFile(file) }
    }
}

#if DEBUG
    #Preview("Media, empty") {
        MediaView(model: .preview())
    }
#endif
