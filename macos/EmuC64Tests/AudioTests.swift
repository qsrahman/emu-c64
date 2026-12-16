import XCTest

@testable import EmuC64

final class AudioPacingTests: XCTestCase {
    func testTheRateIsNudgedTowardsTheTargetFill() {
        let target = AudioPacing.targetFill(sampleRate: 48_000)
        XCTAssertEqual(target, 2400)
        XCTAssertEqual(AudioPacing.correctedRate(sampleRate: 48_000, fill: target), 48_000)
        XCTAssertEqual(AudioPacing.correctedRate(sampleRate: 48_000, fill: 0), 48_240)
        XCTAssertEqual(AudioPacing.correctedRate(sampleRate: 48_000, fill: 100_000), 47_760)
        XCTAssertEqual(AudioPacing.correctedRate(sampleRate: 0, fill: 10), 0)
    }

    func testTheSidIsAskedForMoreSamplesWhenTheMachineRunsSlower() {
        XCTAssertEqual(AudioPacing.emulatedRate(48_000, speed: 100), 48_000)
        XCTAssertEqual(AudioPacing.emulatedRate(48_000, speed: 50), 96_000)
        XCTAssertEqual(AudioPacing.emulatedRate(48_000, speed: 200), 24_000)
        XCTAssertEqual(AudioPacing.emulatedRate(0, speed: 50), 0)
    }

    func testSettingsDefaultsAndLimits() {
        XCTAssertEqual(AudioSettings(nil), AudioSettings())
        XCTAssertEqual(AudioSettings(.init(volume: 7)).volume, 1)
        var muted = AudioSettings()
        muted.muted = true
        XCTAssertEqual(muted.gain, 0)
        XCTAssertEqual(AudioSettings(muted.configuration), muted)
    }
}

/// The path from a program writing SID registers to what the audio callback copies out.
@MainActor
final class AudioPathTests: XCTestCase {
    /// A KERNAL that starts a sawtooth on voice 1 and loops.
    private func toneImages() -> [FirmwareImage] {
        var program = SyntheticFirmware.bytes(for: .kernal)
        var code: [UInt8] = []
        for (register, value) in [(0x18, 0x0F), (0x06, 0xF0), (0x01, 0x1D), (0x04, 0x21)] {
            code += [0xA9, UInt8(value), 0x8D, UInt8(register), 0xD4]
        }
        let here = 0xE000 + code.count
        code += [0x4C, UInt8(here & 0xFF), UInt8(here >> 8)]
        program.replaceSubrange(0..<code.count, with: code)
        return SyntheticFirmware.images.map {
            $0.role == .kernal
                ? FirmwareImage(role: .kernal, bytes: program, sha256: $0.sha256) : $0
        }
    }

    private func loudest(_ buffer: AudioBuffer, count: Int) -> Float {
        let renderer = SampleRenderer(buffer: buffer)
        var output = [Float](repeating: 0, count: count)
        output.withUnsafeMutableBufferPointer {
            renderer.render(into: $0.baseAddress!, count: $0.count)
        }
        return output.map(abs).max() ?? 0
    }

    private func wait(for condition: () -> Bool) async throws {
        for _ in 0..<300 where !condition() {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertTrue(condition())
    }

    func testTheWorkerFillsTheRingOnlyWhileThereIsSomethingToHear() async throws {
        let buffer = try AudioBuffer()
        let controller = EmulatorController(frames: try FrameExchange(), audio: buffer)
        defer { controller.shutdown() }
        controller.setSampleRate(48_000)
        try await controller.powerOn(model: MachineModel(), images: toneImages())

        // Drain the cushion of silence, then the tone arrives.
        _ = loudest(buffer, count: 2400)
        try await wait { buffer.available > 4000 }
        XCTAssertGreaterThan(loudest(buffer, count: 4000), 0.05)

        try await controller.setPaused(true)
        _ = loudest(buffer, count: AudioBuffer.capacity)
        try await Task.sleep(for: .milliseconds(80))
        XCTAssertEqual(buffer.available, 0)

        try await controller.setPaused(false)
        try await controller.setWarp(true)
        _ = loudest(buffer, count: AudioBuffer.capacity)
        try await Task.sleep(for: .milliseconds(80))
        XCTAssertEqual(buffer.available, 0)
    }

    func testAnEmptyRingRendersSilence() throws {
        XCTAssertEqual(loudest(try AudioBuffer(), count: 3000), 0)
    }

    /// Runs the real engine, silently: the render block is called on a real-time thread, where an
    /// accidental actor isolation would trap.
    func testTheAudioDeviceDrainsTheRing() async throws {
        let buffer = try AudioBuffer()
        let output = AudioOutput(buffer: buffer)
        output.setGain(0)
        output.start()
        defer { output.stop() }
        if let problem = output.problem {
            throw XCTSkip(problem)
        }
        XCTAssertGreaterThan(output.sampleRate, 0)
        buffer.restart(cushion: 8000)
        try await wait { buffer.available == 0 }
        output.stop()
        XCTAssertEqual(output.sampleRate, 0)
    }
}
