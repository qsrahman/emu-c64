import Foundation

/// A D64 built for the tests: a disk named TEST holding a BASIC program and a sequential file.
enum SyntheticDisk {
    static func image() -> Data {
        var image = [UInt8](repeating: 0, count: 683 * 256)
        // Where the sectors used here start: tracks 1 to 16 hold 21 each.
        let fileTrack = 16 * 21 * 256
        let header = 357 * 256
        let directory = header + 256

        for track in 1...35 where track != 18 {
            image[header + 4 * track] = 1
        }
        image.replaceSubrange(
            header + 0x90..<header + 0xA7,
            with: Array("TEST".utf8) + [UInt8](repeating: 0xA0, count: 14)
                + Array("AB".utf8) + [0xA0] + Array("2A".utf8))

        func entry(_ slot: Int, type: UInt8, sector: UInt8, name: String) {
            let start = directory + slot * 32
            let padded = Array(name.utf8) + [UInt8](repeating: 0xA0, count: 16 - name.utf8.count)
            image.replaceSubrange(start + 2..<start + 5, with: [type, 17, sector])
            image.replaceSubrange(start + 5..<start + 21, with: padded)
            image[start + 30] = 1
        }
        image[directory + 1] = 0xFF
        entry(0, type: 0x82, sector: 0, name: "HELLO")
        entry(1, type: 0x81, sector: 1, name: "NOTES")

        // An empty BASIC program at $0801: the last byte used is 5, so four bytes.
        image.replaceSubrange(fileTrack..<fileTrack + 6, with: [0, 5, 0x01, 0x08, 0x00, 0x00])
        image.replaceSubrange(fileTrack + 256..<fileTrack + 259, with: [0, 2, 0x41])
        return Data(image)
    }
}
