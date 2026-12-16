import Foundation

/// Names for addresses, from a label file as assemblers write them: VICE's `al C:c000 .name`, or
/// `name = $c000`. Other lines are ignored.
enum LabelFile {
    static let largest = 1 << 20

    static func parse(_ text: String) -> [UInt16: String] {
        var labels: [UInt16: String] = [:]
        for line in text.split(whereSeparator: \.isNewline) {
            let words = line.split(whereSeparator: \.isWhitespace)
            var name: Substring
            var address: Substring
            if words.count >= 3 && words[0] == "al" {
                address = words[1].split(separator: ":").last ?? ""
                name = words[2].drop { $0 == "." }
            } else if words.count >= 3 && words[1] == "=" && words[2].hasPrefix("$") {
                name = words[0]
                address = words[2].dropFirst()
            } else {
                continue
            }
            if let value = UInt16(address, radix: 16), !name.isEmpty {
                labels[value] = String(name)
            }
        }
        return labels
    }
}
