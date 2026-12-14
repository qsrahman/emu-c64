/* All 32 line combinations, transcribed from the bank-switching table at
 * https://www.c64-wiki.com/wiki/Bank_Switching independently of how pla.c decides them. */
#include <stdio.h>

#include "hardware/pla.h"
#include "suites.h"
#include "unity.h"

/* One letter per region $1000, $8000, $A000, $C000, $D000, $E000:
 * R RAM, B BASIC, K KERNAL, C character ROM, I I/O, L cartridge low, H cartridge high,
 * - open. The index is EXROM GAME CHAREN HIRAM LORAM. */
static const char* const modes[32] = {
    "RRRRRR", "RRRRRR", "RRHRCK", "RLHRCK", "RRRRRR", "RRRRIR", "RRHRIK", "RLHRIK",
    "RRRRRR", "RRRRCR", "RRRRCK", "RLBRCK", "RRRRRR", "RRRRIR", "RRRRIK", "RLBRIK",
    "-L--IH", "-L--IH", "-L--IH", "-L--IH", "-L--IH", "-L--IH", "-L--IH", "-L--IH",
    "RRRRRR", "RRRRCR", "RRRRCK", "RRBRCK", "RRRRRR", "RRRRIR", "RRRRIK", "RRBRIK",
};

static const C64Word regions[6] = { 0x1000, 0x8000, 0xA000, 0xC000, 0xD000, 0xE000 };

static C64PlaLines lines_for(unsigned mode) {
    const C64PlaLines lines = { .loram = (mode & 1u) != 0,
                                .hiram = (mode & 2u) != 0,
                                .charen = (mode & 4u) != 0,
                                .game = (mode & 8u) != 0,
                                .exrom = (mode & 16u) != 0 };
    return lines;
}

static char letter(C64PlaTarget target) {
    return "RBKCILH-"[target];
}

static void test_every_mode_reads_as_the_table_says(void) {
    for (unsigned mode = 0; mode < 32; mode++) {
        const C64PlaLines lines = lines_for(mode);
        char actual[7] = { 0 };
        char label[16];

        for (unsigned i = 0; i < 6; i++) {
            actual[i] = letter(c64_pla_cpu_read(&lines, regions[i]));
        }
        (void)snprintf(label, sizeof label, "mode %u", mode);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(modes[mode], actual, label);
        TEST_ASSERT_EQUAL(C64_MAP_RAM, c64_pla_cpu_read(&lines, 0x0002));
    }
}

static void test_writes_reach_the_ram_under_rom(void) {
    for (unsigned mode = 0; mode < 32; mode++) {
        const C64PlaLines lines = lines_for(mode);
        const int ultimax = mode >= 16 && mode < 24;

        for (unsigned i = 0; i < 6; i++) {
            const C64PlaTarget read = c64_pla_cpu_read(&lines, regions[i]);
            C64PlaTarget expected = C64_MAP_RAM;

            if (read == C64_MAP_IO) {
                expected = C64_MAP_IO;
            } else if (ultimax) {
                expected = C64_MAP_OPEN;
            }
            TEST_ASSERT_EQUAL(expected, c64_pla_cpu_write(&lines, regions[i]));
        }
    }
}

static void test_vic_sees_character_rom_in_banks_0_and_2(void) {
    const C64PlaLines plain = lines_for(31);
    const C64PlaLines ultimax = lines_for(16);

    for (unsigned address = 0; address <= 0xFFFF; address += 0x0800) {
        const unsigned bank = address >> 14;
        const unsigned offset = address & 0x3FFF;
        const int chargen = (bank == 0 || bank == 2) && offset >= 0x1000 && offset < 0x2000;

        TEST_ASSERT_EQUAL(chargen ? C64_MAP_CHARGEN : C64_MAP_RAM,
                          c64_pla_vic_read(&plain, (C64Word)address));
        TEST_ASSERT_EQUAL(offset >= 0x3000 ? C64_MAP_ROMH : C64_MAP_RAM,
                          c64_pla_vic_read(&ultimax, (C64Word)address));
    }
}

void run_pla_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_every_mode_reads_as_the_table_says);
    RUN_TEST(test_writes_reach_the_ram_under_rom);
    RUN_TEST(test_vic_sees_character_rom_in_banks_0_and_2);
}
