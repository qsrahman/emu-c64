import Foundation
import XCTest

/// The rules of AGENTS.md section 5, checked on the source: a change that breaks one fails here
/// rather than in review.
final class ArchitectureTests: XCTestCase {
    private let sources = URL(fileURLWithPath: #filePath)
        .deletingLastPathComponent().deletingLastPathComponent().appending(path: "EmuC64")

    private func swiftFiles() throws -> [(path: String, text: String)] {
        let enumerator = try XCTUnwrap(
            FileManager.default.enumerator(at: sources, includingPropertiesForKeys: nil))
        return try enumerator.compactMap { $0 as? URL }
            .filter { $0.pathExtension == "swift" }
            .map {
                (
                    String($0.path.dropFirst(sources.path.count + 1)),
                    try String(contentsOf: $0, encoding: .utf8)
                )
            }
    }

    func testCFunctionsAreCalledOnlyFromTheBridge() throws {
        let call = try NSRegularExpression(pattern: #"\bc64_[a-z0-9_]+\("#)
        var offenders: [String] = []
        for (path, text) in try swiftFiles() where !path.hasPrefix("Bridge/") {
            let range = NSRange(text.startIndex..., in: text)
            if call.firstMatch(in: text, range: range) != nil { offenders.append(path) }
        }
        XCTAssertEqual(offenders, [], "SwiftUI views and models must not call the C API")
    }

    func testOnlyTheBridgeAndAFewTypesSeeTheCModule() throws {
        // Constants for key and switch codes, and the frame size, are all the others need.
        let allowed: Set<String> = [
            "Input/C64KeyID.swift", "Input/JoystickMapper.swift", "Graphics/DisplayRenderer.swift",
        ]
        for (path, text) in try swiftFiles() where text.contains("import C64Core") {
            XCTAssertTrue(
                path.hasPrefix("Bridge/") || allowed.contains(path), "\(path) imports C64Core")
        }
        for (path, text) in try swiftFiles() where path.hasPrefix("Views/") {
            XCTAssertFalse(text.contains("import C64Core"), "\(path) is a view")
        }
    }

    func testOnlyTheWorkerCreatesMachines() throws {
        for (path, text) in try swiftFiles()
        where path != "Controllers/EmulatorWorker.swift" && !path.hasPrefix("Bridge/") {
            XCTAssertFalse(text.contains("try Machine("), "\(path) makes a machine")
            // The controller is the one that starts the worker, and the UI talks to the controller.
            XCTAssertTrue(
                !text.contains("EmulatorWorker(") || path == "Controllers/EmulatorController.swift",
                "\(path) makes a worker")
        }
    }

    /// What the real-time thread runs: nothing here may allocate, wait, log, hop queues or reach
    /// the UI. The text is compared, so a call added later is caught.
    func testTheAudioRenderCallbackKeepsToTheRules() throws {
        let file = try XCTUnwrap(try swiftFiles().first { $0.path == "Audio/AudioOutput.swift" })
        let text = file.text
        let closure = try XCTUnwrap(text.range(of: "return AVAudioSourceNode"))
        let end = try XCTUnwrap(text.range(of: "/// The work of the render block"))
        let renderer = try XCTUnwrap(text.range(of: "func render(into"))
        let parts = [
            String(text[closure.lowerBound..<end.lowerBound]),
            String(text[renderer.lowerBound...]),
        ]
        let forbidden = [
            "Log.", "print(", "NSLog", "DispatchQueue", "DispatchSemaphore", "NSLock", "lock(",
            "Task", "await", "MainActor", "FileManager", "Data(", "Array(", "[Float](", ".allocate",
            "NotificationCenter", "UserDefaults", ".append(", "String(", "DispatchGroup",
        ]
        for part in parts {
            for token in forbidden {
                XCTAssertFalse(part.contains(token), "the render callback uses \(token)")
            }
        }
    }

    func testTheRenderCallbackAndItsBufferAreNotMainActor() throws {
        let file = try XCTUnwrap(try swiftFiles().first { $0.path == "Audio/AudioOutput.swift" })
        XCTAssertTrue(file.text.contains("private nonisolated static func makeSource"))
        XCTAssertTrue(file.text.contains("final class SampleRenderer: @unchecked Sendable"))
        XCTAssertFalse(file.text.contains("@MainActor\nfinal class SampleRenderer"))
    }
}
