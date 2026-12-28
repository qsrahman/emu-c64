# M6502

A cycle-stepped NMOS 6502 in ISO C17: the [mos65xx](https://github.com/qsrahman/mos65xx) library
(MIT, see `LICENSE` here), copied into this package so that the app's Swift package and the CMake
build compile the same files. It knows nothing of the C64.

- **Which commit:** `MOS65XX_COMMIT` holds the commit that was copied.
- **Do not edit the files here.** Change mos65xx, commit it there, then run
  `scripts/sync-mos65xx.sh PATH_TO_MOS65XX`. The script refuses a mos65xx tree with uncommitted
  changes and replaces everything under `Sources/M6502`.
- **API:** `Sources/M6502/include/m6502.h` documents every function; mos65xx's README has a
  quickstart and its `SPECS.md` the rules.
- **Build:** the CMake target `m6502` and the SwiftPM product `M6502` compile every `.c` file under
  `Sources/M6502`; `scripts/validate-build-configs.sh` checks that they agree.
- **How the C64 uses it:** [docs/cpu-6510.md](../../docs/cpu-6510.md).
