# Third-party notices

What Emu C64 contains or uses from others, with licenses. The project itself is MIT ([LICENSE](../LICENSE)).
This list is kept in step with [third_party/README.md](../third_party/README.md), which gives the exact versions.

## Shipped in the app

Nothing. The app is Swift code, the first-party C core (`Packages/C64Core`), the 6502 library
(`Packages/M6502`), and Apple's system frameworks (SwiftUI, AppKit, Metal, MetalKit,
AVFoundation, GameController, CryptoKit), which are used from the operating system and not
redistributed.

`Packages/M6502` is a copy of [mos65xx](https://github.com/qsrahman/mos65xx), the same author's
library, under the MIT license (`Packages/M6502/LICENSE`). The commit that was copied is in
`Packages/M6502/MOS65XX_COMMIT`; `scripts/sync-mos65xx.sh` makes the copy.

The app contains no Commodore ROM, no game and no disk image. The user supplies the BASIC, KERNAL,
character and (from Phase 9) 1541 ROMs, which the app only reads in place ([roms.md](roms.md)).
The app icon is original artwork made for this project.

## Used only to build and test, never shipped

| Component | License | Used for |
|---|---|---|
| [Unity](https://github.com/ThrowTheSwitch/Unity), vendored in `third_party/unity` | MIT | C unit tests |
| [cJSON](https://github.com/DaveGamble/cJSON), vendored in `third_party/cjson` | MIT | the SingleStepTests runner |
| [SingleStepTests/65x02](https://github.com/SingleStepTests/65x02), downloaded on request | MIT | CPU conformance test data |
| [Klaus Dormann's 6502 tests](https://github.com/Klaus2m5/6502_65C02_functional_tests), downloaded on request | GPL-3.0 | CPU test programs, run as data; nothing of them is in the source tree or any build |
| [VICE test programs](https://github.com/libsidplayfp/VICE-testprogs) (checkout `e7aa2aa`), downloaded on request | varies by program; see that repository | VIC-II and CIA timing evidence in [timing.md](timing.md); run as data, never committed or shipped |

Downloaded test material stays out of version control and out of the app.

## Ideas, not code

Features were planned after looking at VirtualC64 and VICE (both GPL). No code, tables or text were
copied from them or from reSID; the SID, the VIC-II and the rest were written from public hardware
documentation and tested against the programs above.

## Checking a release

Before a release, confirm: `git ls-files` contains no `.rom`, `.prg`, `.d64`, `.t64` or `.p00`
file other than synthetic fixtures built in code; the app bundle contains only the executable,
`Info.plist`, `PkgInfo`, the compiled shaders (`default.metallib`), the icon and the asset catalog; and this list matches `third_party/`.
