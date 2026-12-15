import SwiftUI
import UniformTypeIdentifiers

/// While a file is dragged over the view, shows where to drop it to run it (the left half) or to
/// load it without running (the right half).
private struct FileDrop: ViewModifier {
    let open: @MainActor @Sendable (URL, OpenMode) -> Void
    @State private var width: CGFloat = 0
    /// The half under the pointer, while a file is over the view.
    @State private var choice: OpenMode?

    func body(content: Content) -> some View {
        content
            .onGeometryChange(for: CGFloat.self, of: \.size.width) { width = $0 }
            .overlay {
                if let choice {
                    FileDropTargets(choice: choice)
                }
            }
            .onDrop(
                of: [.fileURL],
                delegate: FileDropDelegate(width: width, choice: $choice, open: open))
    }
}

extension View {
    func fileDrop(_ open: @escaping @MainActor @Sendable (URL, OpenMode) -> Void) -> some View {
        modifier(FileDrop(open: open))
    }
}

/// One delegate for the whole view: two drop targets side by side would flicker as the overlay
/// appeared under the pointer.
struct FileDropDelegate: DropDelegate {
    let width: CGFloat
    @Binding var choice: OpenMode?
    let open: @MainActor @Sendable (URL, OpenMode) -> Void

    static func choice(at x: CGFloat, width: CGFloat) -> OpenMode {
        x < width / 2 ? .run : .load
    }

    func dropEntered(info: DropInfo) {
        choice = Self.choice(at: info.location.x, width: width)
    }

    func dropUpdated(info: DropInfo) -> DropProposal? {
        choice = Self.choice(at: info.location.x, width: width)
        return DropProposal(operation: .copy)
    }

    func dropExited(info: DropInfo) {
        choice = nil
    }

    func performDrop(info: DropInfo) -> Bool {
        let mode = Self.choice(at: info.location.x, width: width)
        choice = nil
        guard let provider = info.itemProviders(for: [.fileURL]).first else { return false }
        // A drag leaves the app where it was. What is dropped to be run should not run unseen.
        NSApp.activate()
        let open = open
        _ = provider.loadObject(ofClass: URL.self) { url, _ in
            guard let url else { return }
            Task { @MainActor in open(url, mode) }
        }
        return true
    }
}

private struct FileDropTargets: View {
    let choice: OpenMode

    var body: some View {
        HStack(spacing: 12) {
            target("Run", image: "play.fill", selected: choice == .run)
            target("Load without running", image: "tray.and.arrow.down", selected: choice == .load)
        }
        .padding(12)
        .background(.black.opacity(0.5))
        // The pointer's place is read by the delegate below.
        .allowsHitTesting(false)
    }

    private func target(_ title: String, image: String, selected: Bool) -> some View {
        Label(title, systemImage: image)
            .font(.title2)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(
                selected ? AnyShapeStyle(.tint.opacity(0.6)) : AnyShapeStyle(.regularMaterial),
                in: RoundedRectangle(cornerRadius: 12))
    }
}

#if DEBUG
    #Preview("Drop targets") {
        FileDropTargets(choice: .run)
            .frame(width: 560, height: 420)
    }
#endif
