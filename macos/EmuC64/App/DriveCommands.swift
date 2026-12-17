import SwiftUI
import UniformTypeIdentifiers

/// The Drive menu: the disk in the 1541, and the ones that can be swapped in.
struct DriveCommands: View {
    let model: AppModel

    var body: some View {
        let drive = model.emulator.mode.drive
        let hasDisk = drive.hasDisk || model.diskURL != nil
        Button("Insert Disk…") { model.showingInsertDisk = true }
            .keyboardShortcut("d", modifiers: [.command, .shift])
        Button("New Blank Disk…") { chooseBlankDisk() }
        Button("Eject Disk") { Task { await model.ejectDisk() } }
            .keyboardShortcut("e", modifiers: [.command, .shift])
            .disabled(!hasDisk)
        Button("Show Disk in Finder") {
            if let url = model.diskURL { NSWorkspace.shared.activateFileViewerSelecting([url]) }
        }
        .disabled(model.diskURL == nil)
        Toggle(
            "Write Protected",
            isOn: Binding(
                get: { model.diskIsWriteProtected },
                set: { protected in Task { await model.setDiskWriteProtected(protected) } })
        )
        .disabled(!hasDisk && !drive.attached)
        Button("Load First Program") { model.loadFirstProgram() }
            .keyboardShortcut("l", modifiers: [.command, .shift])
            .disabled(!drive.hasDisk || !model.emulator.mode.powered)
        Divider()
        Button("Next Disk") { Task { await model.nextDisk(offset: 1) } }
            .keyboardShortcut("]", modifiers: [.command, .shift])
            .disabled(model.diskList.count < 2)
        Button("Previous Disk") { Task { await model.nextDisk(offset: -1) } }
            .keyboardShortcut("[", modifiers: [.command, .shift])
            .disabled(model.diskList.count < 2)
        if model.diskList.count > 1 {
            Divider()
            Button("Clear Disk List") { model.clearDiskList() }
        }
        if !model.diskList.isEmpty {
            Divider()
            ForEach(model.diskList, id: \.self) { url in
                Toggle(
                    url.lastPathComponent,
                    isOn: Binding(
                        get: { model.diskURL == url },
                        set: { _ in Task { await model.insertDisk(url) } }))
            }
        }
    }

    private func chooseBlankDisk() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "BLANK.d64"
        panel.allowedContentTypes = [UTType(filenameExtension: "d64")].compactMap(\.self)
        panel.message = "The disk is named for its file, formatted and put in the drive."
        if panel.runModal() == .OK, let url = panel.url {
            Task { await model.newBlankDisk(at: url) }
        }
    }
}
