import SwiftUI

struct EmulatorDisplayContainer: View {
    @State private var renderer = DisplayRenderer()

    var body: some View {
        ZStack {
            if let renderer {
                MetalDisplayView(renderer: renderer)
                    .accessibilityHidden(true)
            } else {
                Color.black
            }
            Text(
                renderer == nil
                    ? "Metal is not available on this Mac"
                    : "Placeholder display. The emulator has no hardware yet."
            )
            .foregroundStyle(.white)
            .padding()
        }
        .aspectRatio(4 / 3, contentMode: .fit)
    }
}
