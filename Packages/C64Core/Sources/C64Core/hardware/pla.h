#ifndef C64_HARDWARE_PLA_H
#define C64_HARDWARE_PLA_H

#include <stdbool.h>

#include "c64_types.h"

/* The PLA's address decoding, as a pure function of its input lines. */

/* Line levels: true is high. With no cartridge, game and exrom are high. */
typedef struct C64PlaLines {
    bool loram;
    bool hiram;
    bool charen;
    bool game;
    bool exrom;
} C64PlaLines;

typedef enum C64PlaTarget {
    C64_MAP_RAM,
    C64_MAP_BASIC,
    C64_MAP_KERNAL,
    C64_MAP_CHARGEN,
    C64_MAP_IO,
    C64_MAP_ROML,
    C64_MAP_ROMH,
    C64_MAP_OPEN /* nothing is selected */
} C64PlaTarget;

/* What the CPU reads from and writes to. Writes under a ROM reach the RAM beneath it, except in
 * Ultimax mode. */
C64PlaTarget c64_pla_cpu_read(const C64PlaLines* lines, C64Word address);
C64PlaTarget c64_pla_cpu_write(const C64PlaLines* lines, C64Word address);
/* What the VIC-II fetches. address is the full 16-bit address: its bank and 14-bit offset. */
C64PlaTarget c64_pla_vic_read(const C64PlaLines* lines, C64Word address);

#endif
