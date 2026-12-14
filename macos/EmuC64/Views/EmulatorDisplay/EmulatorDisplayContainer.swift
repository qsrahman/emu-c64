import SwiftUI

struct EmulatorDisplayContainer: View {
    let renderer: DisplayRenderer?
    let message: String

    var body: some View {
        ZStack {
            if let renderer {
                MetalDisplayView(renderer: renderer)
                    .accessibilityHidden(true)
            } else {
                Color.black
            }
            Text(renderer == nil ? "Metal is not available on this Mac" : message)
            .foregroundStyle(.white)
            .padding()
        }
        .aspectRatio(4 / 3, contentMode: .fit)
    }
}
