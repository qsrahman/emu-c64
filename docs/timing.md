# Timing

| Profile | Clock | Cycles per line | Lines per frame |
|---|---|---|---|
| PAL C64 (6569) | 985,248 Hz | 63 | 312 |
| NTSC C64 (6567R8) | 1,022,727 Hz | 65 | 263 |

The CPU runs one bus cycle at a time ([cpu-6510.md](cpu-6510.md)). Each machine cycle runs the
VIC-II first and then the CPU. **The emulator is not proven cycle-accurate**: the VIC-II follows the
documented behavior and its own tests, and no timing test programs have been run against it.

## VIC-II

Modelled, from a per-cycle table for each chip (`video/vicii.c`), after Christian Bauer's "The MOS
6567/6569 video controller":

- bad lines, c- and g-accesses, VC/RC logic and idle state;
- sprite pointer and data fetches, DMA, Y expansion and BA;
- BA holding the CPU on reads while writes continue;
- all graphics modes, scrolling, both border flip-flops, sprite priority and collisions;
- raster and collision interrupts, and the last fetch left on the data bus.

Not modelled or approximate:

- register changes take effect from the next cycle; finer delays and color-register glitches are not;
- tricks that depend on mid-cycle register timing (FLI, DMA delay, sprite crunch, sprite stretching);
- refresh addresses (refresh cycles read `$3FFF`), the light pen, and the 6567R56A and 8565;
- the palette is a fixed table, without PAL color blending.

## CPU stalls

While the VIC-II holds BA low the CPU repeats its next read and makes no bus access; real hardware
keeps reading the same address, which matters for registers with read side effects. An IRQ is not
polled during a held cycle; an NMI edge is still latched.

## CIA 1 and 2

Modelled: both timers with their start, reload and underflow delays (after Wolfgang Lorenz's "A
Software Model of the CIA6526"), one-shot, force load, timer B counting timer A, output on port B,
the interrupt registers with the line falling a cycle after the flag, the time-of-day clock and
alarm, the ports with the keyboard matrix (including ghosting) and joysticks, the VIC bank and the
serial bus lines.

Approximate or missing: the CNT and FLAG pins (nothing drives them), serial input, the serial output
pin's waveform, the differences between the 6526 and 6526A, and the read-ICR timing bug. The CIA
timer test programs (Lorenz) have not been run.

## SID

`audio/sid.c`, clocked once per CPU cycle. It was written from published descriptions of the chip,
not from another emulator, and is an approximation.

Modelled: the three oscillators with triangle, sawtooth, pulse and noise, sync and ring modulation,
the test bit, the envelopes with their exponential fall and the rate-counter delay bug, the
low/band/high-pass filter with resonance and routing, voice 3 off, volume (audible as samples on the
6581), and reading voice 3's oscillator and envelope.

Approximate or missing:

- **Filter:** a digital state-variable filter. The 6581 cutoff curve is a smooth stand-in; real chips
  differ from each other and distort.
- **Combined waveforms** are the AND of the selected ones.
- **Noise** does not decay or lock up as the real register can.
- **Waveform 0** outputs the midpoint instead of holding the last value and fading.
- No external input or paddles.

### Sample generation

Samples come from emulated time: one every `clock / rate` cycles, after two low-pass stages and a
high-pass that removes the constant offset. The same machine and writes give the same samples. The
app nudges the rate by up to 0.5% to keep about 50 ms buffered against the audio device's clock.
Warp, pause and power off produce nothing.

## Power on

RAM and color RAM start as zeros. Real chips power on in a pattern; zeros keep runs repeatable.
