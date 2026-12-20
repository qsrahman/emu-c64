import SwiftUI

/// The machine's state in words, under the picture. A view of its own, so that the status, which
/// changes ten times a second, does not rebuild the toolbar and close its menus.
struct StatusBar: View {
    static let height: CGFloat = 24

    let model: AppModel

    var body: some View {
        let status = model.emulator.status
        HStack(spacing: 12) {
            icon(state(of: status))
            if status.powered {
                Text(model.renderer?.isNTSC == true ? "NTSC" : "PAL")
                Label("\(status.speed)%", systemImage: "speedometer")
                    .monospacedDigit()
                    .help("Measured speed; set to \(model.speedPercent)%")
            }
            icon(warp(of: status))
            icon(
                model.audioSettings.muted
                    ? Item("Sound off", "speaker.slash.fill", dimmed: true)
                    : Item("Sound on", "speaker.wave.2.fill"))
            if status.catchUps > 0 {
                Label("\(status.catchUps)", systemImage: "exclamationmark.triangle.fill")
                    .help("Fell behind \(status.catchUps) times")
                    .accessibilityLabel("Fell behind \(status.catchUps) times")
            }
            Spacer(minLength: 0)
            if status.drive.attached {
                Image(systemName: "externaldrive.fill")
                    .accessibilityHidden(true)
                DriveIndicator(drive: status.drive, diskName: model.diskURL?.lastPathComponent)
            } else {
                icon(Item("Drive off", "externaldrive.badge.xmark", dimmed: true))
            }
        }
        .labelStyle(.titleAndIcon)
        .font(.caption)
        .lineLimit(1)
        .padding(.horizontal, 10)
        .frame(maxWidth: .infinity)
        .frame(height: Self.height)
        .background(.bar)
    }

    /// An on/off or a state, shown as its symbol; the words are its tooltip and VoiceOver's.
    private struct Item {
        let title: String
        let symbol: String
        let dimmed: Bool

        init(_ title: String, _ symbol: String, dimmed: Bool = false) {
            self.title = title
            self.symbol = symbol
            self.dimmed = dimmed
        }
    }

    private func icon(_ item: Item) -> some View {
        Label(item.title, systemImage: item.symbol)
            .labelStyle(.iconOnly)
            .foregroundStyle(item.dimmed ? .secondary : .primary)
            .help(item.title)
    }

    private func warp(of status: MachineStatus) -> Item {
        if status.warp {
            Item("Warp on", "forward.fill")
        } else if status.motorWarp {
            Item("Warp on (drive)", "forward.fill")
        } else {
            Item("Warp off", "forward", dimmed: true)
        }
    }

    private func state(of status: MachineStatus) -> Item {
        if !status.powered {
            Item("Off", "power", dimmed: true)
        } else if status.jammed {
            Item("Halted", "xmark.octagon.fill")
        } else if status.paused {
            Item("Paused", "pause.fill")
        } else {
            Item("Running", "play.fill")
        }
    }
}

#if DEBUG
    #Preview("Status bar, powered off") {
        StatusBar(model: .preview())
            .frame(width: 640)
    }
#endif
