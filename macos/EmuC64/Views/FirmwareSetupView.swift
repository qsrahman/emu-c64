import SwiftUI

/// Shown at launch while required firmware is missing. Files can be dropped onto it.
struct FirmwareSetupView: View {
    let model: AppModel
    @Environment(\.dismiss) private var dismiss
    @State private var rejected: [String] = []
    @State private var targeted = false
    @State private var choosing = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Set Up Firmware").font(.title2)
            Text(
                "Emu C64 needs the Commodore 64's BASIC, KERNAL and character ROMs. It does not "
                    + "include or download them: use your own, ones you are legally entitled to use."
            )
            ForEach(model.firmware.filter(\.role.isRequired), id: \.role) { report in
                Label(
                    "\(report.role.title): \(report.isUsable ? report.url.path : "needed")",
                    systemImage: report.isUsable ? "checkmark.circle.fill" : "circle"
                )
                .accessibilityValue(report.isUsable ? "found" : "missing")
            }
            Text(
                "Drop the files here, or put them in the ROM folder as "
                    + FirmwareRole.allCases.filter(\.isRequired).map(\.defaultRelativePath)
                    .joined(separator: ", ") + "."
            )
            .foregroundStyle(.secondary)
            if let folder = model.romDirectory {
                Button("Show ROM Folder in Finder") {
                    NSWorkspace.shared.activateFileViewerSelecting([folder])
                }
            }
            VStack(spacing: 8) {
                Image(systemName: "square.and.arrow.down").font(.largeTitle)
                Text("Drop ROM files here")
                Button("Choose Files…") { choosing = true }
            }
            .frame(maxWidth: .infinity)
            .padding(24)
            .accessibilityElement(children: .contain)
            .accessibilityLabel("Drop ROM files here")
            .background {
                RoundedRectangle(cornerRadius: 8)
                    .strokeBorder(style: StrokeStyle(lineWidth: 2, dash: [6]))
                    .foregroundStyle(targeted ? Color.accentColor : Color.secondary)
            }
            .dropDestination(for: URL.self) { urls, _ in
                rejected = model.useFirmwareFiles(urls)
                return true
            } isTargeted: {
                targeted = $0
            }
            if !rejected.isEmpty {
                Label(
                    "Not recognized as a C64 ROM: \(rejected.joined(separator: ", "))",
                    systemImage: "exclamationmark.triangle")
            }
            Text("Files are used where they are; nothing is copied or changed.")
                .foregroundStyle(.secondary)
            HStack {
                Spacer()
                Button(model.missingFirmware.isEmpty ? "Done" : "Later") { dismiss() }
                if model.missingFirmware.isEmpty {
                    Button("Power On") {
                        dismiss()
                        Task { await model.powerOn() }
                    }
                    .keyboardShortcut(.defaultAction)
                }
            }
        }
        .padding(20)
        .frame(width: 560)
        .fileImporter(
            isPresented: $choosing, allowedContentTypes: [.data], allowsMultipleSelection: true
        ) { result in
            if case .success(let urls) = result {
                rejected = model.useFirmwareFiles(urls)
            }
        }
    }
}

#if DEBUG
    #Preview("Firmware setup") {
        FirmwareSetupView(model: .preview())
    }
#endif
