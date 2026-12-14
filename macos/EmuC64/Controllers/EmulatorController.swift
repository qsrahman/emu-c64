/// Will own the machine and its worker thread. There is no machine yet, so it only reports
/// which core is linked.
@MainActor
final class EmulatorController {
    let core = CoreInfo.current()
}
