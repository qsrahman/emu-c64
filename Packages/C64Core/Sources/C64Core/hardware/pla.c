#include "hardware/pla.h"

static bool is_ultimax(const C64PlaLines* lines) {
    return !lines->game && lines->exrom;
}

static C64PlaTarget ultimax_target(C64Word address) {
    if (address < 0x1000) {
        return C64_MAP_RAM;
    }
    if (address >= 0x8000 && address < 0xA000) {
        return C64_MAP_ROML;
    }
    if (address >= 0xD000 && address < 0xE000) {
        return C64_MAP_IO;
    }
    return address >= 0xE000 ? C64_MAP_ROMH : C64_MAP_OPEN;
}

C64PlaTarget c64_pla_cpu_read(const C64PlaLines* lines, C64Word address) {
    if (is_ultimax(lines)) {
        return ultimax_target(address);
    }
    switch (address >> 12) {
        case 0x8:
        case 0x9:
            return !lines->exrom && lines->loram && lines->hiram ? C64_MAP_ROML : C64_MAP_RAM;
        case 0xA:
        case 0xB:
            if (!lines->game) { /* 16 KiB cartridge */
                return lines->hiram ? C64_MAP_ROMH : C64_MAP_RAM;
            }
            return lines->loram && lines->hiram ? C64_MAP_BASIC : C64_MAP_RAM;
        case 0xD:
            if (!lines->loram && !lines->hiram) {
                return C64_MAP_RAM;
            }
            if (lines->charen) {
                return C64_MAP_IO;
            }
            /* A 16 KiB cartridge hides the character ROM unless HIRAM is high. */
            return !lines->game && !lines->hiram ? C64_MAP_RAM : C64_MAP_CHARGEN;
        case 0xE:
        case 0xF:
            return lines->hiram ? C64_MAP_KERNAL : C64_MAP_RAM;
        default:
            return C64_MAP_RAM;
    }
}

C64PlaTarget c64_pla_cpu_write(const C64PlaLines* lines, C64Word address) {
    const C64PlaTarget read = c64_pla_cpu_read(lines, address);

    if (read == C64_MAP_IO) {
        return C64_MAP_IO;
    }
    if (is_ultimax(lines)) {
        return read == C64_MAP_RAM ? C64_MAP_RAM : C64_MAP_OPEN;
    }
    return C64_MAP_RAM;
}

C64PlaTarget c64_pla_vic_read(const C64PlaLines* lines, C64Word address) {
    if (is_ultimax(lines)) {
        return (address & 0x3000u) == 0x3000u ? C64_MAP_ROMH : C64_MAP_RAM;
    }
    /* The character ROM appears at $1000 in banks 0 and 2. */
    return (address & 0x7000u) == 0x1000u ? C64_MAP_CHARGEN : C64_MAP_RAM;
}
