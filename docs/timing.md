# Timing

| Profile | Clock | Cycles per line | Lines per frame |
|---|---|---|---|
| PAL C64 (6569) | 985,248 Hz | 63 | 312 |
| NTSC C64 (6567R8) | 1,022,727 Hz | 65 | 263 |

The CPU runs one bus cycle at a time ([cpu-6510.md](cpu-6510.md)). Each master cycle runs the
VIC-II, then both CIAs, then the CPU, then the SID, all from one counter.

**The emulator is not cycle-accurate.** What is described below as tested has a test behind it, and
[Test programs](#test-programs) shows how much of an outside suite passes.

## VIC-II

Modelled, from a per-cycle table for each chip (`video/vicii.c`), after Christian Bauer's "The MOS
6567/6569 video controller":

- bad lines, c- and g-accesses, VC/RC logic and idle state, including bad lines forced mid-line;
- the three cycles after BA falls in which the chip reads `$FF` from the matrix;
- sprite pointer and data fetches, DMA, Y expansion, sprite crunch and BA;
- BA holding the CPU on reads while writes continue;
- all graphics modes, scrolling, both border flip-flops, sprite priority and collisions;
- a match of the bottom border line in any cycle closing the border later, and the vertical border
  blanking the graphics bits while their colors still follow the mode and the last matrix data;
- a sprite shown only if it is still enabled when its display is turned on, the change reaching the
  X comparison from the fifth pixel of cycle 58;
- the sprite sequencers around their own fetches: held while the data is read, stopped and
  reloaded in the second cycle, started again by any later X match, and loading idle bytes without
  DMA. These follow the behaviour of VICE's VIC-II, whose source was read for it; no code was
  copied;
- the light pen latch (`$D013`, `$D014` and its interrupt), driven by CIA 1's port B bit 4: once per
  frame, not on the last line, and again as a frame starts if the line is still low;
- the raster counter going back to 0 one cycle into the first line;
- a CPU write to `$00` or `$01` storing the VIC-II's fetch of that cycle in the RAM underneath;
- color register writes showing from the second pixel of the cycle they are made in;
- sprite priority and X expansion writes reaching the sprite sequencers from the seventh pixel of
  that cycle, and multicolor writes from the eighth, flipping the flop that pairs the data bits
  unless X expansion holds the dot; offsets fitted to the VICE `spritesplit` reference images; a new sprite X is compared from the next cycle;
- `ECM`, `BMM` and `MCM` writes changing the color of graphics pixels from the fifth to the seventh
  pixel of that cycle, at offsets fitted to the VICE `videomode` reference images;
- collisions reaching `$D01E`, `$D01F` and their interrupts a cycle after their pixels;
- the Y expansion flip-flops toggling after a `$D017` write in cycle 55 is made;
- the five DRAM refresh reads of each line, counting down from `$3FFF` at the start of a frame;
- raster and collision interrupts, and the last fetch left on the data bus.

Not modelled or approximate:

- scroll, priority and memory pointer writes take effect from the next cycle, later than on the
  chip. Mode writes change the pixels from the fifth of their cycle, after VICE's VIC-II, whose
  source was read for it (no code was copied); `videomode`, `modesplit` and `vicii_reg_timing` still
  differ from the references;
- FLD by late `$D011` writes, and some sprite corner cases (`spritevssprite`, and two pixels of
  `sb_sprite_fetch`);
- the 6567R56A and the 8565/8562;
- the palette is a fixed table, without PAL color blending.

## CPU stalls

While the VIC-II holds BA low the CPU repeats its next read and makes no bus access; real hardware
keeps reading the same address, which matters for registers with read side effects. The IRQ input is
still watched, and an NMI edge latched, so an interrupt that arrives then is polled as soon as the CPU
goes on, and one already seen is not forgotten. A held read that precedes a carry into the address's
high byte comes out with the high byte fixed. `CLI` and `SEI` change I while held in their second cycle ([cpu-6510.md](cpu-6510.md)). The
VICE `irqdma` programs check this against dumps from real machines.

## CIA 1 and 2

Modelled: both timers with their start, reload and underflow delays (after Wolfgang Lorenz's "A
Software Model of the CIA6526"), one-shot, force load, a latch written in the cycle of a reload, timer B counting timer A, the 6526
losing a timer B flag when the interrupt register was read a cycle before, output on port B,
the interrupt registers with the line falling a cycle after the flag, the time-of-day clock and
alarm (digits that are not BCD, AM and PM, the mains divider), serial output (below), the ports
with the keyboard matrix (including ghosting) and joysticks, the VIC bank and the serial bus
lines.

The serial lines are now shared with the 1541 when one is attached (see below).

Serial output: CNT changes two cycles after a timer A underflow, the flag rises with the fifteenth
change, an underflow right after another is lost (so a latch of zero moves CNT once), and turning
the port around in mid byte raises the flag. These follow the `cia-sdr` programs, all of which pass,
and the behaviour of VICE's CIA, whose source was read for it; no code was copied.

Approximate or missing: the CNT and FLAG pins (nothing outside drives them), the SP pin and serial
input, and the 6526A. Three test programs still fail: `dd0dtest`, not diagnosed, and the two
`cia-sp-test` programs for the older chip, where one read of the interrupt register differs by a
cycle or so.

## VIA 6522 and the 1541's clock

Modelled: both timers (a timer loaded with N sets its flag N+2 cycles after the write, and a
free-running one repeats every N+2), T1's PB7 output, T2 counting PB6 pulses and reloading its low
byte as the shift register's clock, the port registers with
input latching, CA1, CA2, CB1 and CB2 with edge selection, handshake, pulse and manual outputs, and
the flag and enable registers. It is to the cycle, not the half cycle. Not modeled: the shift
register (the register holds its value and nothing shifts), which the 1541 does not use.

The drive runs at 1,000,000 Hz against the C64's 985,248 Hz (PAL) or 1,022,727 Hz (NTSC). Each master
cycle adds 1,000,000 to an accumulator, and a drive cycle runs each time it reaches the master
clock, so over any second the drive gets exactly 1,000,000. The drive samples the bus half a drive
cycle before its own cycle ends, so a change the computer made closer to that end is seen a cycle
later; without this delay a drive that waits for ATN and then sends on a fixed count is early one
time in fifteen. The computer sees what the drive pulled as soon as the drive's cycle has run.

## The disk

The disk turns as bytes, not bits. One byte passes the head every 26, 28, 30 or 32 drive cycles
(density zones 3 to 0, set by VIA 2's PB5 and PB6), which makes a track 7692, 7142, 6666 or 6250
bytes at 300 rpm. When a byte passes, the drive raises CA1 (byte-ready, falling edge) and pulses the
CPU's SO pin if CA2 is high; reading PA gives the byte. A run of two or more `$FF` bytes is sync:
PB7 is low during it, and its flag drops one byte before the first data byte is ready, because DOS
clears V between the two. The head moves one half track per stepper step (PB0-PB1 phases), and when
it changes track the position is carried over in proportion. Writing (CB2 low) stores PA at the
byte position. Not modeled: bit timing within a byte, flux transitions, speed variation, weak bits,
half-track reads (they give garbage), and the head's travel time beyond the mechanical step.

## SID

`audio/sid.c`, clocked once per CPU cycle. It was written from published descriptions of the chip,
not from another emulator, and is an approximation.

Modelled: the three oscillators with triangle, sawtooth, pulse and noise, sync and ring modulation,
the test bit, the envelopes with their exponential fall, the rate-counter delay bug and the cycle or
two by which gate writes and steps lag, the oscillators' power-on value, the output a voice with no
waveform holds until it drains, the
noise register's two-cycle shift, its slow fill under the test bit and the wear that other waveforms
combined with it write back, the 8580's one-cycle delay on sawtooth and triangle, what a readable
register leaves on the bus, the
low/band/high-pass filter with resonance and routing, voice 3 off, volume (audible as samples on the
6581), and reading voice 3's oscillator and envelope.

Approximate or missing:

- **Filter:** a digital state-variable filter. The 6581 cutoff curve is a smooth stand-in; real chips
  differ from each other and distort.
- **Combined waveforms** are the AND of the selected ones.
- **Noise writeback:** what is written back is the AND above, so with a moving accumulator it can
  differ from a real chip. Whether letting go of the test bit writes back first follows a rule fitted
  to the readings in VICE's `wb_testsuite`; it matches 121 of the 128 cases, and the rest vary on
  real chips too.
- **Drain time** of a voice with no waveform: about 0.1 s on the 6581 and 1 s on the 8580, where real
  chips vary widely.
- No external input or paddles.

### Sample generation

Samples come from emulated time: one every `clock / rate` cycles, after two low-pass stages and a
high-pass that removes the constant offset. The same machine and writes give the same samples. The
app nudges the rate by up to 0.5% to keep about 50 ms buffered against the audio device's clock.
Warp, pause and power off produce nothing.

At a speed other than 100% the SID is asked for proportionally more or fewer samples per emulated
second, so the device still gets its own rate and the pitch follows the speed.

## Power on

RAM starts as alternating runs of 64 bytes of `$00` and `$FF`, color RAM as zeros. Real chips vary;
a fixed pattern keeps runs repeatable.

## Test programs

`tests/external/testbench.py` runs the programs of the
[VICE test suite](https://github.com/libsidplayfp/VICE-testprogs) (checkout `e7aa2aa`) that apply
to a 6569 or 6567R8, a 6526, a 6581 or 8580 and a 1541 with a D64 disk. Screenshot tests compare
every pixel with VICE's reference image.
The programs are not part of this repository. Results on 2026-12-25:

| Group | Passing |
|---|---|
| CIA | 121 / 124 |
| CPU | 114 / 114 |
| Drive | 39 / 40 |
| Interrupts | 28 / 29 |
| Lorenz 2.15 | 293 / 294 |
| SID | 147 / 167 |
| VIC-II, exit code | 30 / 33 |
| VIC-II, screenshot | 180 / 199 |
| **Total** | **952 / 1000** |

The largest known causes of failure:

- the SID: programs that compare combined waveforms with readings from real chips, which the AND
  does not reproduce, and a few noise and envelope timing details;
- the VIC-II items listed above (the `videomode1` and `videomode2` screenshots are marked unsafe
  references in the test list);
- the drive: `drive-emu-check`, which needs the inertia of the read head to be modeled;
- two interrupt tests: Lorenz `cia1tab`, and `ackraster`, which appears to depend on the CIA timer's
  phase when it starts.

## Speed

On an Apple M4 Pro the headless release build runs about nine times faster than real time, PAL and
NTSC, with video and sound.
