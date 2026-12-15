import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

enum Screenshot {
    struct WriteError: LocalizedError {
        let errorDescription: String?
    }

    /// Writes the chosen part of a frame as a PNG, one image pixel per emulated pixel. An existing
    /// file is never replaced.
    static func save(
        _ frame: CapturedFrame, border: BorderChoice, to directory: URL, date: Date = .now
    ) throws -> URL {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd 'at' HH.mm.ss"
        let name = "Emu C64 \(formatter.string(from: date))"
        var url = directory.appending(path: "\(name).png")
        var number = 2
        while FileManager.default.fileExists(atPath: url.path) {
            url = directory.appending(path: "\(name) \(number).png")
            number += 1
        }

        guard let cropped = image(of: frame, border: border),
            let destination = CGImageDestinationCreateWithURL(
                url as CFURL, UTType.png.identifier as CFString, 1, nil)
        else {
            throw WriteError(errorDescription: "There is no picture to save")
        }
        CGImageDestinationAddImage(destination, cropped, nil)
        guard CGImageDestinationFinalize(destination) else {
            throw WriteError(errorDescription: "Could not write \(url.path)")
        }
        return url
    }

    /// The chosen part of a frame as PNG bytes, or nil if there is no picture yet.
    static func pngData(_ frame: CapturedFrame, border: BorderChoice) -> Data? {
        let data = NSMutableData()
        guard let cropped = image(of: frame, border: border),
            let destination = CGImageDestinationCreateWithData(
                data, UTType.png.identifier as CFString, 1, nil)
        else { return nil }
        CGImageDestinationAddImage(destination, cropped, nil)
        return CGImageDestinationFinalize(destination) ? data as Data : nil
    }

    private static func image(of frame: CapturedFrame, border: BorderChoice) -> CGImage? {
        // The frame is BGRA with an opaque alpha byte: little-endian 32-bit, alpha first.
        let layout = CGBitmapInfo.byteOrder32Little.rawValue
            | CGImageAlphaInfo.noneSkipFirst.rawValue
        guard frame.sequence != 0,
            let provider = CGDataProvider(data: frame.pixels as CFData),
            let image = CGImage(
                width: frame.width, height: frame.height, bitsPerComponent: 8, bitsPerPixel: 32,
                bytesPerRow: frame.width * 4, space: CGColorSpaceCreateDeviceRGB(),
                bitmapInfo: CGBitmapInfo(rawValue: layout), provider: provider, decode: nil,
                shouldInterpolate: false, intent: .defaultIntent)
        else { return nil }
        return image.cropping(to: frame.crop(for: border))
    }
}
