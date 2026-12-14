import SwiftUI
import UniformTypeIdentifiers

struct FirmwareManagerView: View {
    /// What the open panel is choosing.
    private enum Target {
        case directory
        case file(FirmwareRole)
    }

    let model: AppModel
    @Environment(\.dismiss) private var dismiss
    @State private var target = Target.directory
    @State private var choosing = false

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Firmware").font(.title2)
            Text(
                "Use your own ROM images, ones you are legally entitled to use. "
                    + "Changes apply at the next power on.")

            HStack {
                LabeledContent("ROM folder", value: model.romDirectory?.path ?? "unavailable")
                    .textSelection(.enabled)
                Spacer()
                Button("Choose…") { choose(.directory) }
                Button("Default") { model.setROMDirectory(nil) }
            }
            Divider()
            ForEach(model.firmware, id: \.role) { report in
                row(report)
                Divider()
            }
            if let error = model.actionError {
                Label(error, systemImage: "exclamationmark.triangle")
            }
            HStack {
                Button("Rescan") { model.refreshFirmware() }
                Spacer()
                Button("Done") { dismiss() }
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(20)
        .frame(width: 680)
        .onAppear { model.refreshFirmware() }
        .fileImporter(
            isPresented: $choosing, allowedContentTypes: contentTypes, onCompletion: chosen)
    }

    private var contentTypes: [UTType] {
        if case .directory = target { [.folder] } else { [.data] }
    }

    private func row(_ report: FirmwareReport) -> some View {
        HStack(alignment: .top) {
            VStack(alignment: .leading, spacing: 2) {
                Text(report.role.title + (report.role.isRequired ? "" : " (optional)"))
                    .font(.headline)
                Text(report.url.path)
                Text(sizes(report))
                if let sha256 = report.sha256 {
                    Text("SHA-256 \(sha256.hex)").font(.caption.monospaced())
                }
                Text(status(report.status))
            }
            .textSelection(.enabled)
            Spacer()
            Button("Choose…") { choose(.file(report.role)) }
                .accessibilityLabel("Choose \(report.role.title) ROM")
            Button("Default") { model.setROMFile(nil, for: report.role) }
                .accessibilityLabel("Use default \(report.role.title) ROM")
        }
    }

    private func sizes(_ report: FirmwareReport) -> String {
        let expected = report.role.expectedSize.map { "\($0) bytes" } ?? "depends on the drive"
        let actual = report.size.map { "\($0) bytes" } ?? "none"
        return "Expected \(expected), found \(actual)"
    }

    private func status(_ status: FirmwareReport.Status) -> String {
        switch status {
        case .missing: "Missing"
        case .invalid(let reason): "Invalid: \(reason)"
        case .valid(let revision): "Valid: \(revision)"
        case .unrecognized: "Unrecognized revision (will be used)"
        }
    }

    private func choose(_ new: Target) {
        target = new
        choosing = true
    }

    private func chosen(_ result: Result<URL, Error>) {
        guard case .success(let url) = result else { return }
        switch target {
        case .directory: model.setROMDirectory(url)
        case .file(let role): model.setROMFile(url, for: role)
        }
    }
}
