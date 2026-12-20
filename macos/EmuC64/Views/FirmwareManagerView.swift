import SwiftUI
import UniformTypeIdentifiers

struct FirmwareManagerView: View {
    /// What the open panel is choosing.
    private enum Target {
        case directory
        case file(FirmwareRole)
    }

    let model: AppModel
    @State private var target = Target.directory
    @State private var choosing = false

    var body: some View {
        Form {
            Section {
                LabeledContent("ROM folder") {
                    Button("Choose…") { choose(.directory) }
                    Button("Default") { model.setROMDirectory(nil) }
                }
                path(model.romDirectory?.path ?? "unavailable")
            } footer: {
                Text(
                    "Use your own ROM images, ones you are legally entitled to use. "
                        + "Changes apply at the next power on.")
            }
            Section {
                ForEach(model.firmware, id: \.role) { report in
                    row(report)
                }
            }
            if let error = model.actionError {
                Label(error, systemImage: "exclamationmark.triangle")
            }
            Button("Rescan") { model.refreshFirmware() }
        }
        .formStyle(.grouped)
        .onAppear { model.refreshFirmware() }
        .fileImporter(
            isPresented: $choosing, allowedContentTypes: contentTypes, onCompletion: chosen)
    }

    private var contentTypes: [UTType] {
        if case .directory = target { [.folder] } else { [.data] }
    }

    /// One line for each image; where it is and what it holds are behind the triangle.
    private func row(_ report: FirmwareReport) -> some View {
        DisclosureGroup {
            path(report.url.path)
            LabeledContent("Size", value: sizes(report))
            if let sha256 = report.sha256 {
                LabeledContent("SHA-256") {
                    Text(sha256.hex)
                        .font(.caption.monospaced())
                        .textSelection(.enabled)
                }
            }
            Button("Use Default Location") { model.setROMFile(nil, for: report.role) }
                .accessibilityLabel("Use default \(report.role.title) ROM")
        } label: {
            HStack {
                Image(systemName: symbol(report))
                    .foregroundStyle(color(report))
                    .accessibilityHidden(true)
                VStack(alignment: .leading) {
                    Text(report.role.title + (report.role.isRequired ? "" : " (optional)"))
                    Text(status(report.status))
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
                Spacer()
                Button("Choose…") { choose(.file(report.role)) }
                    .accessibilityLabel("Choose \(report.role.title) ROM")
            }
        }
    }

    private func path(_ path: String) -> some View {
        Text(path)
            .font(.caption)
            .foregroundStyle(.secondary)
            .lineLimit(1)
            .truncationMode(.middle)
            .help(path)
            .textSelection(.enabled)
    }

    private func sizes(_ report: FirmwareReport) -> String {
        guard let size = report.size else { return "\(report.role.expectedSize) bytes expected" }
        return size == report.role.expectedSize
            ? "\(size) bytes" : "\(size) bytes, \(report.role.expectedSize) expected"
    }

    private func symbol(_ report: FirmwareReport) -> String {
        if report.isUsable {
            "checkmark.circle.fill"
        } else if case .invalid = report.status {
            "exclamationmark.triangle.fill"
        } else {
            "circle"
        }
    }

    private func color(_ report: FirmwareReport) -> Color {
        if report.isUsable {
            .green
        } else if case .invalid = report.status {
            .orange
        } else {
            .secondary
        }
    }

    private func status(_ status: FirmwareReport.Status) -> String {
        switch status {
        case .missing: "Missing"
        case .invalid(let reason): "Invalid: \(reason)"
        case .valid(let revision): "Valid: \(revision)"
        case .unrecognized: "Ready (unrecognized revision)"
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

#if DEBUG
    #Preview("Firmware") {
        FirmwareManagerView(model: .preview())
            .frame(width: 680, height: 560)
    }
#endif
