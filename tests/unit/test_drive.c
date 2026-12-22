/* The 1541 as a computer on the serial bus. Its ROM here is a few bytes of 6502 code written for
 * each test, so these show the CPU, the VIAs, the clock and the three lines working, not DOS. The
 * computer's side is driven through CIA 2's registers, as the KERNAL does. */
#include <string.h>

#include "core/state_io.h"
#include "machine/machine.h"
#include "machine/machine_internal.h"
#include "suites.h"
#include "unity.h"

enum { CIA2_PORT_A = 0xDD00, CIA2_DDR_A = 0xDD02 };
enum { ATN_OUT = 0x08, CLK_OUT = 0x10, DATA_OUT = 0x20, CLK_IN = 0x40, DATA_IN = 0x80 };

static const uint8_t fingerprint[C64_SHA256_SIZE] = { 1 };
static C64Machine* machine;
static C64Error error;
static C64Byte basic[C64_BASIC_SIZE];
static C64Byte kernal[C64_KERNAL_SIZE];
static C64Byte chargen[C64_CHARGEN_SIZE];
static C64Byte rom[C64_DRIVE1541_ROM_SIZE];

static void stop(void) {
    c64_machine_destroy(machine);
    machine = NULL;
}

/* A machine whose KERNAL spins at $E000, with the drive ROM holding `code` at $C000 (and the
 * handler at $C100), if there is a drive. Port A of CIA 2 is set up as the KERNAL does: bits 3-5
 * are outputs, with nothing pulled. */
static void start(C64VideoStandard standard, const uint8_t* code, size_t length, bool drive) {
    const C64MachineModel model = { standard, C64_SID_6581 };

    stop();
    memset(basic, 0xB0, sizeof basic);
    memset(kernal, 0xEA, sizeof kernal);
    memset(chargen, 0xC0, sizeof chargen);
    memcpy(kernal, (const C64Byte[]){ 0x4C, 0x00, 0xE0 }, 3);
    kernal[0x1FFC] = 0x00;
    kernal[0x1FFD] = 0xE0;
    memset(rom, 0xEA, sizeof rom);
    memcpy(rom, code, length);
    rom[0x3FFC] = 0x00; /* reset vector $C000 */
    rom[0x3FFD] = 0xC0;
    rom[0x3FFE] = 0x00; /* IRQ vector $C100 */
    rom[0x3FFF] = 0xC1;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_create(&model, &machine, &error));
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_OK, c64_machine_load_firmware(machine, C64_FIRMWARE_BASIC, basic, sizeof basic,
                                                 fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_load_firmware(machine, C64_FIRMWARE_KERNAL, kernal,
                                                    sizeof kernal, fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_load_firmware(machine, C64_FIRMWARE_CHARGEN, chargen,
                                                    sizeof chargen, fingerprint, &error));
    if (drive) {
        TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                              c64_machine_load_firmware(machine, C64_FIRMWARE_DRIVE1541, rom,
                                                        sizeof rom, fingerprint, &error));
        TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_set_drive_attached(machine, true, &error));
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_machine_power_on(machine, &error),
                                  error.message);
    c64_machine_poke(machine, CIA2_DDR_A, 0x3F);
    c64_machine_poke(machine, CIA2_PORT_A, 0x03);
}

static void run(uint64_t cycles) {
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(machine, cycles, &error));
}

/* What the computer reads on CIA 2 port A, and what it holds on the bus. */
static C64Byte port_a(void) {
    return c64_machine_peek(machine, CIA2_PORT_A);
}

static void pull(C64Byte lines) {
    c64_machine_poke(machine, CIA2_PORT_A, (C64Byte)(0x03 | lines));
}

static void test_drive_cpu_runs_its_rom(void) {
    /* A 16-bit counter in $10-$11, counted up forever. */
    static const uint8_t code[] = { 0xE6, 0x10, 0xD0, 0x02, 0xE6, 0x11, 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;

    start(C64_VIDEO_PAL, code, sizeof code, true);
    run(10000);
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_TRUE(status.attached);
    TEST_ASSERT_TRUE(status.pc >= 0xC000 && status.pc <= 0xC008);
    /* A pass takes 11 cycles, and 10000 PAL cycles are about 10150 of the drive's. */
    const unsigned passes = machine->drive.ram[0x10] | ((unsigned)machine->drive.ram[0x11] << 8);
    TEST_ASSERT_UINT_WITHIN(20, 920, passes);
    TEST_ASSERT_FALSE(status.led);
    TEST_ASSERT_FALSE(status.motor);
}

static void test_drive_clock_is_one_megahertz_on_either_standard(void) {
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;

    start(C64_VIDEO_PAL, code, sizeof code, true);
    run(985248); /* one second of the PAL clock */
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_UINT64_WITHIN(1, 1000000, status.cycles);

    start(C64_VIDEO_NTSC, code, sizeof code, true);
    run(1022727);
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_UINT64_WITHIN(1, 1000000, status.cycles);
    stop();
}

static void test_drive_receives_interrupts_from_its_vias(void) {
    static const uint8_t code[] = {
        0x78,                         /* SEI */
        0xA9, 0x40, 0x8D, 0x0B, 0x1C, /* ACR: T1 free-running */
        0xA9, 0xC0, 0x8D, 0x0E, 0x1C, /* IER: enable T1 */
        0xA9, 0xFF, 0x8D, 0x04, 0x1C, /* T1 latch low */
        0xA9, 0x01, 0x8D, 0x05, 0x1C, /* start: $01FF, a period of 513 cycles */
        0x58,                         /* CLI */
        0x4C, 0x16, 0xC0,             /* JMP * */
    };
    static const uint8_t handler[] = { 0xEE, 0x30, 0x00, 0xAD, 0x04, 0x1C, 0x40 };
    uint8_t image[0x200] = { 0 };

    memcpy(image, code, sizeof code);
    memcpy(image + 0x100, handler, sizeof handler);
    start(C64_VIDEO_PAL, image, sizeof image, true);
    run(20000); /* 20300 drive cycles */
    TEST_ASSERT_UINT8_WITHIN(3, 38, machine->drive.ram[0x30]);
}

static void test_the_drive_only_exists_when_attached_and_the_rom_is_there(void) {
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;
    const C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };

    start(C64_VIDEO_PAL, code, sizeof code, false);
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_FALSE(status.attached);
    TEST_ASSERT_EQUAL_UINT64(0, status.cycles);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_STATE,
                          c64_machine_set_drive_attached(machine, true, &error)); /* powered on */
    c64_machine_power_off(machine);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_MISSING_FIRMWARE,
                          c64_machine_set_drive_attached(machine, true, &error));
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_UNSUPPORTED_FORMAT,
        c64_machine_load_firmware(machine, C64_FIRMWARE_DRIVE1541, rom, 100, fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_OK, c64_machine_load_firmware(machine, C64_FIRMWARE_DRIVE1541, rom, sizeof rom,
                                                 fingerprint, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_set_drive_attached(machine, true, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_power_on(machine, &error));
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_TRUE(status.attached);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_machine_set_drive_attached(NULL, true, &error));
    (void)model;
    stop();
}

static void test_the_drive_pulls_data_and_clk_and_the_computer_sees_them(void) {
    static const uint8_t code[] = {
        0xA9, 0x1A, 0x8D, 0x02, 0x18,             /* DDRB: bits 1, 3 and 4 are outputs */
        0xA9, 0x02, 0x8D, 0x00, 0x18,             /* DATA OUT: pulls DATA low */
        0xAD, 0x20, 0x00,                         /* wait for the flag at $20 */
        0xF0, 0xFB, 0xA9, 0x08, 0x8D, 0x00, 0x18, /* then CLK OUT instead */
        0xAD, 0x21, 0x00,                         /* wait for the flag at $21 */
        0xF0, 0xFB, 0xA9, 0x00, 0x8D, 0x00, 0x18, /* and let go of both */
        0x4C, 0x1F, 0xC0,
    };

    start(C64_VIDEO_PAL, code, sizeof code, true);
    run(2000);
    TEST_ASSERT_EQUAL_HEX8(0, port_a() & DATA_IN); /* read as 0 while pulled low */
    TEST_ASSERT_EQUAL_HEX8(CLK_IN, port_a() & CLK_IN);
    machine->drive.ram[0x20] = 1;
    run(100);
    TEST_ASSERT_EQUAL_HEX8(DATA_IN, port_a() & DATA_IN);
    TEST_ASSERT_EQUAL_HEX8(0, port_a() & CLK_IN);
    machine->drive.ram[0x21] = 1;
    run(100);
    TEST_ASSERT_EQUAL_HEX8(DATA_IN | CLK_IN, port_a() & (DATA_IN | CLK_IN));
    stop();
}

/* Copies VIA 1's port B and the interrupt flags into $20 and $21, with CA1 set to rise. */
static const uint8_t observer[] = {
    0xA9, 0x1A, 0x8D, 0x02, 0x18, /* DDRB */
    0xA9, 0x01, 0x8D, 0x0C, 0x18, /* PCR: CA1 on a rising edge, which is ATN being asserted */
    0xAD, 0x00, 0x18, 0x8D, 0x20, 0x00, 0xAD, 0x0D, 0x18, 0x8D, 0x21, 0x00, 0x4C, 0x0A, 0xC0,
};

static void test_the_drive_reads_what_the_computer_pulls_inverted(void) {
    start(C64_VIDEO_PAL, observer, sizeof observer, true);
    run(500);
    TEST_ASSERT_EQUAL_HEX8(0x00, machine->drive.ram[0x20] & 0xFF & ~0x1A); /* nothing on the bus */

    pull(CLK_OUT);
    run(100);
    TEST_ASSERT_EQUAL_HEX8(0x04, machine->drive.ram[0x20] & 0x85); /* CLK IN is 1 for low */
    pull(DATA_OUT);
    run(100);
    TEST_ASSERT_EQUAL_HEX8(0x01, machine->drive.ram[0x20] & 0x85);
    pull(CLK_OUT | DATA_OUT);
    run(100);
    TEST_ASSERT_EQUAL_HEX8(0x05, machine->drive.ram[0x20] & 0x85);
    /* The computer's own pull reads back to it as a low line. */
    TEST_ASSERT_EQUAL_HEX8(0, port_a() & (CLK_IN | DATA_IN));
    stop();
}

static void test_atn_reaches_the_drive_as_a_pin_and_an_interrupt_flag(void) {
    start(C64_VIDEO_PAL, observer, sizeof observer, true);
    run(500);
    TEST_ASSERT_EQUAL_HEX8(0x00, machine->drive.ram[0x21] & 0x02);
    pull(ATN_OUT);
    run(100);
    TEST_ASSERT_EQUAL_HEX8(0x80, machine->drive.ram[0x20] & 0x80); /* ATN IN reads 1 for low */
    TEST_ASSERT_EQUAL_HEX8(0x02, machine->drive.ram[0x21] & 0x02); /* CA1 flag */
    stop();
}

static void test_a_drive_answers_atn_by_itself_until_it_acknowledges(void) {
    /* Waits for ATN IN, then sets ATNA. */
    static const uint8_t code[] = {
        0xA9, 0x1A, 0x8D, 0x02, 0x18, 0xAD, 0x00, 0x18, 0x10,
        0xFB, 0xA9, 0x10, 0x8D, 0x00, 0x18, 0x4C, 0x0F, 0xC0,
    };
    static const uint8_t spin[] = { 0x4C, 0x00, 0xC0 };

    /* A drive that has not acknowledged yet holds DATA low while ATN is asserted. */
    start(C64_VIDEO_PAL, spin, sizeof spin, true);
    run(500);
    pull(ATN_OUT);
    run(50);
    TEST_ASSERT_EQUAL_HEX8(0, port_a() & DATA_IN);
    /* Without a drive nothing answers: the line stays high. */
    start(C64_VIDEO_PAL, spin, sizeof spin, false);
    run(500);
    pull(ATN_OUT);
    run(50);
    TEST_ASSERT_EQUAL_HEX8(DATA_IN, port_a() & DATA_IN);

    /* DOS acknowledges with ATNA, which lets DATA go; releasing ATN lets ATNA go back. */
    start(C64_VIDEO_PAL, code, sizeof code, true);
    run(500);
    TEST_ASSERT_EQUAL_HEX8(DATA_IN, port_a() & DATA_IN);
    pull(ATN_OUT);
    run(1);
    TEST_ASSERT_EQUAL_HEX8(0, port_a() & DATA_IN); /* at once: the gate needs no CPU */
    run(100);
    TEST_ASSERT_EQUAL_HEX8(DATA_IN, port_a() & DATA_IN);
    stop();
}

static void test_soft_reset_restarts_the_drive_without_clearing_its_ram(void) {
    static const uint8_t code[] = { 0xE6, 0x10, 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;

    start(C64_VIDEO_PAL, code, sizeof code, true);
    run(2000);
    const uint8_t before = machine->drive.ram[0x10];
    TEST_ASSERT_TRUE(before != 0);
    machine->drive.ram[0x11] = 0x77;
    c64_machine_reset(machine);
    TEST_ASSERT_EQUAL_HEX8(before, machine->drive.ram[0x10]);
    TEST_ASSERT_EQUAL_HEX8(0x77, machine->drive.ram[0x11]);
    run(30); /* the reset sequence, then the loop again */
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_TRUE(status.pc >= 0xC000 && status.pc <= 0xC004);
    TEST_ASSERT_NOT_EQUAL_UINT8(before, machine->drive.ram[0x10]);
    stop();
}

static uint8_t blank_disk[174848];
static uint8_t state[1u << 20];

static unsigned counter(void) {
    return (unsigned)(machine->drive.ram[0x10] | (machine->drive.ram[0x11] << 8));
}

/* A state of a machine with a drive holds the drive's CPU and RAM and the disk with what the head
 * has written to it, and carries on the same: a run from the state gives what the original run did. */
static uint32_t get32(const uint8_t* at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static void put32(uint8_t* at, uint32_t value) {
    for (unsigned i = 0; i < 4; i++) {
        at[i] = (uint8_t)(value >> (8 * i));
    }
}

/* Rewrites a saved state with the drive's section as version 1, which lacked the last byte of its
 * CPU and the eight bytes versions 3 and 4 put at its end. Returns the new length. */
static size_t make_drive_version_1(uint8_t* bytes, size_t length) {
    size_t cpu_length = 0;

    for (size_t at = 24; at < length; at += 16 + get32(bytes + at + 8)) {
        uint32_t payload = get32(bytes + at + 8);

        if (memcmp(bytes + at, "CPU ", 4) == 0) {
            cpu_length = payload;
        } else if (memcmp(bytes + at, "DRVE", 4) == 0) {
            const size_t end = at + 16 + payload;
            const size_t late = 8;

            memmove(bytes + end - late, bytes + end, length - end);
            length -= late;
            payload -= (uint32_t)late;
            /* The drive's CPU follows the ROM fingerprint and the clock phase. */
            const size_t gone = at + 16 + 32 + 4 + cpu_length - 1;

            memmove(bytes + gone, bytes + gone + 1, length - gone - 1);
            bytes[at + 4] = 1; /* version */
            put32(bytes + at + 8, payload - 1);
            put32(bytes + at + 12, c64_crc32(bytes + at + 16, payload - 1));
            put32(bytes + 16, (uint32_t)(length - 1));
            put32(bytes + 20, c64_crc32(bytes, 20));
            return length - 1;
        }
    }
    TEST_FAIL_MESSAGE("no drive section");
    return 0;
}

static void test_a_state_carries_the_drive_and_its_disk(void) {
    static const uint8_t code[] = { 0xE6, 0x10, 0xD0, 0x02, 0xE6, 0x11, 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;
    size_t written;
    unsigned expected;

    start(C64_VIDEO_PAL, code, sizeof code, true);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK,
        c64_machine_insert_disk(machine, blank_disk, sizeof blank_disk, false, &error),
        error.message);
    run(5000);
    machine->drive.disk->gcr[2][100] ^= 0x5A; /* the head has written to track 3 */
    const uint8_t written_byte = machine->drive.disk->gcr[2][100];
    machine->drive.disk->dirty[2] = true;
    machine->drive.disk->modified = true;
    machine->drive.disk->write_protected = true;
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK,
        c64_machine_save_state(machine, NULL, 0, state, sizeof state, &written, &error),
        error.message);
    TEST_ASSERT_EQUAL_UINT(c64_machine_state_size(machine, 0), written);
    static uint8_t old[sizeof state];
    memcpy(old, state, written);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK,
        c64_machine_load_state(machine, old, make_drive_version_1(old, written), &error),
        error.message);
    run(20000);
    expected = counter();
    TEST_ASSERT_TRUE(expected > 5000 / 11);

    run(1234); /* wander off, and the disk changes */
    c64_machine_eject_disk(machine);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK, c64_machine_load_state(machine, state, written, &error), error.message);
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_TRUE(status.attached && status.disk && status.modified && status.write_protected);
    TEST_ASSERT_EQUAL_HEX8(written_byte, machine->drive.disk->gcr[2][100]);
    TEST_ASSERT_TRUE(machine->drive.disk->dirty[2]);
    TEST_ASSERT_FALSE(machine->drive.disk->dirty[3]);
    run(20000);
    TEST_ASSERT_EQUAL_UINT(expected, counter());
    stop();
}

static void test_a_state_without_a_drive_detaches_the_drive_that_is_there(void) {
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;
    size_t written;

    start(C64_VIDEO_PAL, code, sizeof code, false);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_save_state(machine, NULL, 0, state,
                                                                sizeof state, &written, &error));
    start(C64_VIDEO_PAL, code, sizeof code, true);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK, c64_machine_load_state(machine, state, written, &error), error.message);
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_FALSE(status.attached);
    stop();
}

static void test_a_state_with_a_drive_needs_the_drive_rom_and_the_same_one(void) {
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    C64DriveStatus status;
    size_t written;

    start(C64_VIDEO_PAL, code, sizeof code, true);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_save_state(machine, NULL, 0, state,
                                                                sizeof state, &written, &error));
    machine->drive_fingerprint[0] ^= 1;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INCOMPATIBLE,
                          c64_machine_load_state(machine, state, written, &error));
    start(C64_VIDEO_PAL, code, sizeof code, false);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_MISSING_FIRMWARE,
                          c64_machine_load_state(machine, state, written, &error));
    c64_machine_get_drive_status(machine, &status);
    TEST_ASSERT_FALSE(status.attached);
    stop();
}

static void test_a_damaged_drive_state_is_refused_and_changes_nothing(void) {
    static const uint8_t code[] = { 0xE6, 0x10, 0x4C, 0x00, 0xC0 };
    size_t written;

    start(C64_VIDEO_PAL, code, sizeof code, true);
    run(3000);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_save_state(machine, NULL, 0, state,
                                                                sizeof state, &written, &error));
    /* A shorter state cannot hold the section it says it has. */
    for (size_t cut = written - 1; cut > written - 40; cut--) {
        const unsigned before = counter();

        TEST_ASSERT_TRUE(c64_machine_load_state(machine, state, cut, &error) != C64_RESULT_OK);
        TEST_ASSERT_EQUAL_UINT(before, counter());
    }
    stop();
}

/* The head reads a disk the way DOS does: motor on, wait for the sync, then a byte at each BVC. */
static void test_the_head_reads_the_first_header_of_track_18(void) {
    static const uint8_t code[] = {
        0xA9, 0x6F, 0x8D, 0x02, 0x1C, /* DDRB of VIA 2 */
        0xA9, 0xEE, 0x8D, 0x0C, 0x1C, /* PCR: SOE on, read mode */
        0xA9, 0x44, 0x8D, 0x00, 0x1C, /* motor on, the speed of tracks 18-24 */
        0x2C, 0x00, 0x1C, 0x30, 0xFB, /* wait for SYNC */
        0xAD, 0x01, 0x1C, 0xB8,       /* read, CLV */
        0xA2, 0x00, 0x50, 0xFE, 0xB8, 0xAD, 0x01, 0x1C, 0x95,
        0x20, 0xE8, 0xE0, 0x10, 0xD0, 0xF3, 0x4C, 0x27, 0xC0,
    };
    uint8_t expected[16];

    start(C64_VIDEO_PAL, code, sizeof code, true);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        C64_RESULT_OK,
        c64_machine_insert_disk(machine, blank_disk, sizeof blank_disk, false, &error),
        error.message);
    run(20000);
    memcpy(expected, machine->drive.disk->gcr[17] + 5, sizeof expected);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, &machine->drive.ram[0x20], sizeof expected);
    stop();
}

void run_drive_tests(void) {
    RUN_TEST(test_drive_cpu_runs_its_rom);
    RUN_TEST(test_drive_clock_is_one_megahertz_on_either_standard);
    RUN_TEST(test_drive_receives_interrupts_from_its_vias);
    RUN_TEST(test_the_drive_only_exists_when_attached_and_the_rom_is_there);
    RUN_TEST(test_the_drive_pulls_data_and_clk_and_the_computer_sees_them);
    RUN_TEST(test_the_drive_reads_what_the_computer_pulls_inverted);
    RUN_TEST(test_atn_reaches_the_drive_as_a_pin_and_an_interrupt_flag);
    RUN_TEST(test_a_drive_answers_atn_by_itself_until_it_acknowledges);
    RUN_TEST(test_soft_reset_restarts_the_drive_without_clearing_its_ram);
    RUN_TEST(test_a_state_carries_the_drive_and_its_disk);
    RUN_TEST(test_a_state_without_a_drive_detaches_the_drive_that_is_there);
    RUN_TEST(test_a_state_with_a_drive_needs_the_drive_rom_and_the_same_one);
    RUN_TEST(test_a_damaged_drive_state_is_refused_and_changes_nothing);
    RUN_TEST(test_the_head_reads_the_first_header_of_track_18);
}
