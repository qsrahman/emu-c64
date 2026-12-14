# Timing

| Profile | Clock | Cycles per line | Lines per frame |
|---|---|---|---|
| PAL | 985,248 Hz | 63 | 312 |
| NTSC | 1,022,727 Hz | 65 | 263 |

The CPU is stepped one bus cycle at a time ([cpu-6510.md](cpu-6510.md)). The machine is **not**
cycle-accurate: nothing steals cycles from the CPU yet.

## Placeholders until the real chips arrive

| Chip | What exists | What is missing |
|---|---|---|
| VIC-II (Phase 3, 6) | Registers as storage, raster counter, raster-compare latch in `$D019` | Video, raster interrupt, sprites, badlines |
| CIA 1 and 2 (Phase 4) | Registers as storage; port pins read high unless driven low | Timers, interrupts, keyboard, joystick |
| SID (Phase 5) | Reads return open bus; writes are ignored | Everything |

Without CIA timers there is no 60 Hz interrupt, so the KERNAL does not scan the keyboard, blink the
cursor or advance `TI`.

## Power on

RAM and color RAM start as zeros. Real chips power on in a pattern; zeros keep runs repeatable.
