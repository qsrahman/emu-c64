// Renders Design/AppIcon.svg into the app icon set. Run from the repository root:
//   swift macos/Design/render-icon.swift macos
// AppKit ignores SVG filters, so shadows and glows are drawn with plain shapes and gradients.
import AppKit

let root = URL(fileURLWithPath: CommandLine.arguments[1])
let set = root.appending(path: "EmuC64/Assets.xcassets/AppIcon.appiconset")
try FileManager.default.createDirectory(at: set, withIntermediateDirectories: true)
let image = NSImage(contentsOf: root.appending(path: "Design/AppIcon.svg"))!

var entries: [[String: String]] = []
for points in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let pixels = points * scale
        let bitmap = NSBitmapImageRep(
            bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels, bitsPerSample: 8,
            samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB,
            bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
        image.draw(in: NSRect(x: 0, y: 0, width: pixels, height: pixels))
        NSGraphicsContext.restoreGraphicsState()
        let name = "icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"
        try bitmap.representation(using: .png, properties: [:])!.write(to: set.appending(path: name))
        entries.append([
            "filename": name, "idiom": "mac", "scale": "\(scale)x", "size": "\(points)x\(points)",
        ])
    }
}
let info: [String: Any] = ["author": "xcode", "version": 1]
for (url, json) in [
    (set.appending(path: "Contents.json"), ["images": entries, "info": info] as [String: Any]),
    (set.deletingLastPathComponent().appending(path: "Contents.json"), ["info": info]),
] {
    try JSONSerialization.data(withJSONObject: json, options: [.prettyPrinted, .sortedKeys]).write(to: url)
}
