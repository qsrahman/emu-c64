import SwiftUI

struct MainWindowView: View {
    let model: AppModel

    var body: some View {
        VStack(spacing: 0) {
            EmulatorDisplayContainer(renderer: model.renderer)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(.black)

            VStack(alignment: .leading, spacing: 4) {
                ForEach(model.diagnostics, id: \.self) { diagnostic in
                    Label(diagnostic, systemImage: "exclamationmark.triangle")
                }
                LabeledContent("Data", value: model.dataDirectory?.path ?? "unavailable")
                LabeledContent("ROMs", value: model.romDirectory?.path ?? "unavailable")
                LabeledContent("Core", value: model.core.version)
            }
            .textSelection(.enabled)
            .font(.callout)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(10)
        }
        .frame(minWidth: 640, minHeight: 520)
    }
}
