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

Reads return open bus and writes are ignored until Phase 5.

## Power on

RAM and color RAM start as zeros. Real chips power on in a pattern; zeros keep runs repeatable.
