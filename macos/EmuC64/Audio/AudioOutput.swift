import AVFoundation

/// Plays the sample ring through `AVAudioEngine`. Failure leaves the emulator running silently.
@MainActor
final class AudioOutput {
    /// Why there is no sound, if there should be.
    private(set) var problem: String?
    /// Samples per second the ring is read at; 0 while stopped.
    private(set) var sampleRate: UInt32 = 0
    /// Called after a device change has given a new rate.
    var onRateChange: ((UInt32) -> Void)?

    private let buffer: AudioBuffer
    private var engine: AVAudioEngine?
    private var observer: NSObjectProtocol?
    private var gain: Float = 1

    init(buffer: AudioBuffer) {
        self.buffer = buffer
    }

    func start() {
        stop()
        let engine = AVAudioEngine()
        let device = engine.outputNode.outputFormat(forBus: 0)
        // Run the ring at the device's rate so that nothing needs resampling.
        let rate = device.sampleRate > 0 ? device.sampleRate : 48_000
        guard let format = AVAudioFormat(standardFormatWithSampleRate: rate, channels: 1) else {
            problem = "No sound: unsupported output format"
            return
        }
        let source = Self.makeSource(format: format, buffer: buffer)
        engine.attach(source)
        engine.connect(source, to: engine.mainMixerNode, format: format)
        engine.mainMixerNode.outputVolume = gain
        do {
            try engine.start()
        } catch {
            problem = "No sound: \(error.localizedDescription)"
            Log.app.error("audio failed: \(error.localizedDescription, privacy: .public)")
            return
        }
        self.engine = engine
        sampleRate = UInt32(rate)
        problem = nil
        // Posted when the output device or its format changes; the engine has stopped by then.
        observer = NotificationCenter.default.addObserver(
            forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main
        ) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self else { return }
                self.start()
                self.onRateChange?(self.sampleRate)
            }
        }
    }

    func stop() {
        if let observer {
            NotificationCenter.default.removeObserver(observer)
        }
        observer = nil
        engine?.stop()
        engine = nil
        sampleRate = 0
        problem = nil
    }

    func setGain(_ gain: Float) {
        self.gain = gain
        engine?.mainMixerNode.outputVolume = gain
    }

    /// Built outside the main actor: the render block runs on a real-time thread, so it must not
    /// be isolated, and it may not allocate, lock or log.
    private nonisolated static func makeSource(
        format: AVAudioFormat, buffer: AudioBuffer
    ) -> AVAudioSourceNode {
        let renderer = SampleRenderer(buffer: buffer)
        return AVAudioSourceNode(format: format) { _, _, frameCount, output in
            let channels = UnsafeMutableAudioBufferListPointer(output)
            guard let first = channels.first?.mData else { return noErr }
            renderer.render(
                into: first.assumingMemoryBound(to: Float.self), count: Int(frameCount))
            return noErr
        }
    }
}

/// The work of the render block: ring samples to floating point, through memory allocated once.
///
/// `@unchecked Sendable`: only the audio thread uses it after creation.
final class SampleRenderer: @unchecked Sendable {
    private static let chunk = 1024

    private let buffer: AudioBuffer
    private let scratch = UnsafeMutablePointer<Int16>.allocate(capacity: chunk)

    init(buffer: AudioBuffer) {
        self.buffer = buffer
        scratch.initialize(repeating: 0, count: Self.chunk)
    }

    deinit {
        scratch.deallocate()
    }

    func render(into output: UnsafeMutablePointer<Float>, count: Int) {
        var done = 0
        while done < count {
            let part = min(count - done, Self.chunk)
            buffer.read(into: scratch, count: part)
            for index in 0..<part {
                output[done + index] = Float(scratch[index]) / 32768
            }
            done += part
        }
    }
}
