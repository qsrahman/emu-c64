import SwiftUI

struct EmulatorDisplayContainer: View {
    let model: AppModel

    var body: some View {
        let status = model.emulator.status
        ZStack {
            if let renderer = model.renderer {
                // Passing the settings makes a change redraw a paused picture.
                MetalDisplayView(
                    renderer: renderer, input: model.input, settings: model.settings,
                    animating: status.powered && !status.paused,
                    pausedAt: status.paused ? status.cycles : 0
                )
            } else {
                Color.black
            }
            // A hosted NSView does not reach the accessibility tree, so this stands in for it. The
            // picture itself cannot be read aloud; the value is the machine's state in words.
            Color.clear
                .allowsHitTesting(false)
                .accessibilityElement()
                .accessibilityLabel("Commodore 64 display")
                .accessibilityValue(model.summary(of: status))
                .accessibilityAddTraits(.isImage)
            if let message = message(for: status) {
                Text(message)
                    .foregroundStyle(.white)
                    .padding(8)
                    .background(.black.opacity(0.6), in: .rect(cornerRadius: 6))
            }
        }
    }

    private func message(for status: MachineStatus) -> String? {
        if model.renderer == nil {
            "Metal is not available on this Mac"
        } else if !status.powered {
            "Powered off"
        } else if status.jammed {
            "The CPU is halted. Reset to continue."
        } else if status.paused && status.stoppedByDebugger {
            status.watchHit.map { "Watchpoint: \($0.text)" }
                ?? "Stopped by the debugger at \(hex(status.pc))"
        } else if status.paused {
            "Paused"
        } else {
            nil
        }
    }
}

#if DEBUG
    #Preview("Display, powered off") {
        EmulatorDisplayContainer(model: .preview())
            .frame(width: 640, height: 440)
    }
#endif
