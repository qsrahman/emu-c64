import SwiftUI

/// The 1541's light and where its head is, as on the drive's front.
struct DriveIndicator: View {
    let drive: DriveStatus
    let diskName: String?

    var body: some View {
        HStack(spacing: 6) {
            // An outline, so the light can be seen off, against a dark picture too.
            Circle()
                .fill(drive.led ? Color.red : Color.clear)
                .overlay(Circle().strokeBorder(drive.led ? Color.red : Color.gray, lineWidth: 1.5))
                .frame(width: 10, height: 10)
            Text(summary)
                .font(.caption.monospacedDigit())
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 4)
        .foregroundStyle(.white)
        .background(.black.opacity(0.6), in: .capsule)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(
            "Disk drive, \(drive.led ? "light on" : "light off"), \(detail)")
    }

    private var summary: String {
        drive.hasDisk && drive.motor && drive.track > 0 ? "\(detail), track \(drive.track)" : detail
    }

    private var detail: String {
        guard drive.hasDisk else { return "no disk" }
        var text = diskName ?? "disk"
        if drive.writeProtected { text += " (protected)" }
        if drive.modified { text += " •" }
        return text
    }
}
