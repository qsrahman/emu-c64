#if DEBUG
    import Foundation

    extension AppModel {
        /// A model for SwiftUI previews: a data folder of its own in the temporary directory, so a
        /// preview never reads the user's ROMs or touches their settings.
        static func preview() -> AppModel {
            let model = AppModel(
                environment: [:],
                applicationSupport: URL.temporaryDirectory.appending(path: "emu-c64-previews"),
                playsAudio: false)
            model.showingSetup = false
            return model
        }
    }
#endif
