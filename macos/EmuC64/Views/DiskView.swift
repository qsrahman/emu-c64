import SwiftUI

/// The mounted disk's directory. Double-clicking a program restarts the machine and loads it.
struct DiskView: View {
    let model: AppModel
    @Environment(\.openWindow) private var openWindow
    @State private var selection: Int?

    var body: some View {
        if let disk = model.disk {
            VStack(spacing: 0) {
                header(for: disk)
                Divider()
                List(disk.files, selection: $selection) { file in
                    row(for: file)
                }
                .contextMenu(forSelectionType: Int.self) { ids in
                    Button("Run") { run(ids, on: disk) }
                        .disabled(!isProgram(ids, on: disk))
                } primaryAction: { ids in
                    if isProgram(ids, on: disk) {
                        run(ids, on: disk)
                    }
                }
                Divider()
                footer(for: disk)
            }
            .frame(minWidth: 320, minHeight: 300)
            // A selection means nothing on another disk.
            .onChange(of: model.diskMounts) { selection = nil }
        } else {
            ContentUnavailableView {
                Label("No Disk", systemImage: "opticaldiscdrive")
            } description: {
                Text("Open a D64 disk image, or drop one on the main window.")
            }
            .frame(minWidth: 320, minHeight: 300)
        }
    }

    private func header(for disk: Disk) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text("\"\(disk.name)\" \(disk.id)")
                .font(.system(.headline, design: .monospaced))
            Text(model.diskURL?.lastPathComponent ?? "")
                .font(.caption)
                .foregroundStyle(.secondary)
            if disk.isDamaged {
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

    private func row(for file: DiskFile) -> some View {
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

    private func footer(for disk: Disk) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                Text("\(disk.blocksFree) blocks free")
                Spacer()
                Button("Eject") { model.ejectDisk() }
            }
            Text("Double-click a program to run it. There is no disk drive yet, so a program that "
                + "loads more from the disk will not work.")
                .font(.caption)
                .foregroundStyle(.secondary)
        }
        .padding(10)
    }

    private func isProgram(_ ids: Set<Int>, on disk: Disk) -> Bool {
        disk.files.contains { ids.contains($0.id) && $0.kind == .prg }
    }

    private func run(_ ids: Set<Int>, on disk: Disk) {
        guard let file = disk.files.first(where: { ids.contains($0.id) }) else { return }
        // To the machine's window, which takes the keyboard and shows anything to be said.
        openWindow(id: "main")
        Task { await model.runDiskFile(file) }
    }
}

#if DEBUG
    #Preview("Disk, empty") {
        DiskView(model: .preview())
    }
#endif
