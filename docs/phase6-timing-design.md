# Phase 6 design note: the timing gaps left after Phase 3

Phase 3 already runs one CPU bus access and one VIC-II cycle per master cycle from a single counter,
with BA holding the CPU's reads through RDY. None of that is replaced. This note lists what the VICE
test programs show to be missing, and how each gap is closed and tested.

## Baseline (2026-12-14)

`tests/external/testbench.py` runs the programs of the VICE test suite that apply to a PAL or NTSC
C64 with a 6569/6567R8 and 6526. Before any Phase 6 change to the core's behavior:
477 of 793 pass. Screenshot tests compare every pixel with VICE's reference images.

## Gaps and how they are closed

| Gap | Evidence | Change | Test |
|-----|----------|--------|------|
| A color register write shows 7 pixels later than on the chip | `spritesplit`, `screenpos`, `videomode` | Choose each pixel's color source when the pixel is made, look the register up one cycle later | unit test on a mid-line border write; screenshots |
| A bad line that starts mid-line reads the matrix at once | `dmadelay`, `flibug`, `colorfetchbug` | For the first three cycles of BA the video chip does not yet own the bus: read `$FF` and the CPU's nibble | unit test; screenshots |
| The vertical border is only checked at the left edge | Bauer section 3.9; `border` | Also check in the last cycle of the line | unit test |
| RAM powers on as zeros | `border-250`, `dentest`: software relies on `$3FFF` being `$FF` | Alternate 64 bytes of `$00` and `$FF`, still repeatable | unit test |
| Delays of mode, scroll and memory pointer writes | `videomode`, `fldscroll`, `split-tests` | Delay the affected bits as the failing images show | screenshots |
| Sprite crunch and late sprite register writes | `spritecrunch`, `spriteenable`, `spritebug` | Model the MCBASE update on a `$D017` write | screenshots |
| CIA timer and NMI corner cases | Lorenz `cia*`, `nmi`; `CIA`, `interrupts` | One case at a time against the test's expected values | the test programs |
| No mid-instruction state or trace outside the CPU | needed by Phase 8 | Read-only state snapshot and an optional per-cycle trace callback, no allocation or formatting | unit tests |

## Outcome (2026-12-14)

603 of 793 pass, none lost against the baseline; [timing.md](timing.md) has the table. Closed: color
register delay, late bad lines, sprite crunch, the RAM pattern, `DEN` and the vertical border in the
last and first cycles, repeated raster interrupts, and the trace hook. Mode and pointer write delays,
FLD, `irqdma`, the CIA corner cases and most sprite register corner cases remain open.

The unstable opcodes were added after this note, at the owner's request
([cpu-6510.md](cpu-6510.md#opcodes)); 86 of the passes come from them.

## Not in this phase

- Newer chip revisions (8565, 8562, 6526A) and the light pen.
- Tests that need a disk, a cartridge or a person.

## Migration risks

- The one-cycle color delay moves where output is written; a mistake shows as a shifted picture.
- The RAM pattern changes what software sees after power-on, so frame hashes and traces change.
