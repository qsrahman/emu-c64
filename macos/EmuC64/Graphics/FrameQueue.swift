/// The frames taken from the machine and not yet shown, oldest first.
///
/// A display that refreshes about as often as the machine publishes (NTSC is 59.83 frames a
/// second, a 60 Hz screen 60) sees a frame arrive just before or just after each draw, so any
/// jitter puts two frames between draws and one of them is lost when only the newest is shown.
/// Holding one in reserve and showing them in order loses none; at worst a frame is shown twice,
/// about every six seconds, when the display gets ahead. It costs up to one frame of delay.
struct FrameQueue {
    /// Two are enough to ride out a late or early frame. More would add delay and no smoothness,
    /// and a machine that runs faster than the display (warp) has to drop frames anyway.
    static let capacity = 2

    private(set) var waiting: [CapturedFrame] = []
    private var newest: UInt64 = 0

    /// Adds a frame the machine published and returns how many frames are lost for good because
    /// of it: any numbers skipped since the last, and the oldest waiting frame if the queue was
    /// full. A number lower than the last is a new machine, whose numbering starts again.
    mutating func push(_ frame: CapturedFrame) -> Int {
        var lost = 0
        if frame.sequence < newest {
            waiting.removeAll()
        } else if newest != 0 {
            lost += Int(frame.sequence - newest - 1)
        }
        newest = frame.sequence
        waiting.append(frame)
        while waiting.count > Self.capacity {
            waiting.removeFirst()
            lost += 1
        }
        return lost
    }

    /// The frame to show next, or nil if the one on the screen is still the newest.
    mutating func next() -> CapturedFrame? {
        waiting.isEmpty ? nil : waiting.removeFirst()
    }
}
