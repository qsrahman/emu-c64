import SwiftUI

/// The machine's state in words, under the picture. A view of its own, so that the status, which
/// changes ten times a second, does not rebuild the toolbar and close its menus.
struct StatusBar: View {
    static let height: CGFloat = 24

    let model: AppModel

    var body: some View {
        let status = model.emulator.status
        HStack(spacing: 14) {
            Text(state(of: status))
            if status.powered {
                Text(model.renderer?.isNTSC == true ? "NTSC" : "PAL")
                Text("\(status.speed)%")
                    .monospacedDigit()
                    .help("Measured speed; set to \(model.speedPercent)%")
            }
            Text(warp(of: status))
                .foregroundStyle(status.warp || status.motorWarp ? .primary : .secondary)
            Text(model.audioSettings.muted ? "Sound off" : "Sound on")
            if status.catchUps > 0 {
                Text("Fell behind \(status.catchUps) times")
            }
            Spacer(minLength: 0)
            if status.drive.attached {
                DriveIndicator(drive: status.drive, diskName: model.diskURL?.lastPathComponent)
            } else {
                Text("Drive off")
                    .foregroundStyle(.secondary)
            }
        }
        .font(.caption)
        .lineLimit(1)
        .padding(.horizontal, 10)
        .frame(maxWidth: .infinity)
        .frame(height: Self.height)
        .background(.bar)
    }

    private func warp(of status: MachineStatus) -> String {
        status.warp ? "Warp on" : status.motorWarp ? "Warp on (drive)" : "Warp off"
    }

    private func state(of status: MachineStatus) -> String {
        if !status.powered {
            "Off"
        } else if status.jammed {
            "Halted"
        } else if status.paused {
            "Paused"
        } else {
            "Running"
        }
    }
}

#if DEBUG
    #Preview("Status bar, powered off") {
        StatusBar(model: .preview())
            .frame(width: 640)
    }
#endif
