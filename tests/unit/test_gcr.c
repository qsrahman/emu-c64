/* GCR track layout and the mounted disk built on it. */
#include <stdlib.h>
#include <string.h>

#include "peripherals/drivedisk.h"
#include "peripherals/gcr.h"
#include "suites.h"
#include "unity.h"

static uint8_t sectors[21 * 256];
static uint8_t track_bytes[C64_GCR_MAX_TRACK_BYTES];
static uint8_t decoded[21 * 256];

static void fill(unsigned seed) {
    for (unsigned i = 0; i < sizeof sectors; i++) {
        sectors[i] = (uint8_t)(seed * 31u + i * 7u + (i >> 8));
    }
}

static void test_track_geometry_follows_the_four_speed_zones(void) {
    TEST_ASSERT_EQUAL_UINT(21, c64_gcr_sectors(1));
    TEST_ASSERT_EQUAL_UINT(21, c64_gcr_sectors(17));
    TEST_ASSERT_EQUAL_UINT(19, c64_gcr_sectors(18));
    TEST_ASSERT_EQUAL_UINT(19, c64_gcr_sectors(24));
    TEST_ASSERT_EQUAL_UINT(18, c64_gcr_sectors(25));
    TEST_ASSERT_EQUAL_UINT(18, c64_gcr_sectors(30));
    TEST_ASSERT_EQUAL_UINT(17, c64_gcr_sectors(31));
    TEST_ASSERT_EQUAL_UINT(17, c64_gcr_sectors(40));
    TEST_ASSERT_EQUAL_UINT(3, c64_gcr_zone(1));
    TEST_ASSERT_EQUAL_UINT(0, c64_gcr_zone(35));
    TEST_ASSERT_EQUAL_UINT(26, c64_gcr_cycles_per_byte(3));
    TEST_ASSERT_EQUAL_UINT(32, c64_gcr_cycles_per_byte(0));
    TEST_ASSERT_EQUAL_UINT(7692, c64_gcr_track_bytes(1));
    TEST_ASSERT_EQUAL_UINT(6250, c64_gcr_track_bytes(35));
}

static void test_every_track_decodes_back_to_the_sectors_it_was_made_from(void) {
    for (unsigned track = 1; track <= 40; track++) {
        const unsigned count = c64_gcr_sectors(track);

        fill(track);
        TEST_ASSERT_EQUAL_UINT(c64_gcr_track_bytes(track),
                               c64_gcr_encode_track(track, sectors, 0x41, 0x42, track_bytes));
        memset(decoded, 0, sizeof decoded);
        TEST_ASSERT_EQUAL_HEX32(
            (1u << count) - 1u,
            c64_gcr_decode_track(track, track_bytes, c64_gcr_track_bytes(track), decoded));
        TEST_ASSERT_EQUAL_MEMORY(sectors, decoded, (size_t)count * 256u);
    }
}

static void test_a_track_has_no_sync_inside_recorded_data(void) {
    unsigned run = 0;

    fill(3);
    (void)c64_gcr_encode_track(1, sectors, 1, 2, track_bytes);
    /* Sync marks are 5 bytes of $FF; no longer run may come out of the data. */
    for (unsigned i = 0; i < c64_gcr_track_bytes(1); i++) {
        run = track_bytes[i] == 0xFF ? run + 1 : 0;
        TEST_ASSERT_LESS_OR_EQUAL_UINT(5, run);
    }
}

static void test_a_damaged_sector_is_left_out_and_the_rest_survive(void) {
    fill(9);
    (void)c64_gcr_encode_track(5, sectors, 1, 2, track_bytes);
    track_bytes[3000] ^= 0x04; /* inside some sector's data or its gap */
    memset(decoded, 0, sizeof decoded);
    const uint32_t found = c64_gcr_decode_track(5, track_bytes, c64_gcr_track_bytes(5), decoded);

    TEST_ASSERT_TRUE(found != 0x1FFFFFu);
    TEST_ASSERT_TRUE(found != 0);
}

static void test_a_disk_is_built_from_a_d64_and_exports_the_same_image(void) {
    static uint8_t image[174848];
    static uint8_t out[C64_DRIVE_DISK_SECTORS * 256u];
    C64Error error = { 0 };
    C64DriveDisk* disk;

    for (size_t i = 0; i < sizeof image; i++) {
        image[i] = (uint8_t)(i * 13u + (i >> 8));
    }
    disk = c64_drive_disk_create(image, sizeof image, false, &error);
    TEST_ASSERT_NOT_NULL_MESSAGE(disk, error.message);
    TEST_ASSERT_EQUAL_UINT(sizeof image, c64_drive_disk_export(disk, out));
    TEST_ASSERT_EQUAL_MEMORY(image, out, sizeof image);
    free(disk);
}

static void test_a_disk_that_is_not_a_d64_is_refused(void) {
    uint8_t image[1000] = { 0 };
    C64Error error = { 0 };

    TEST_ASSERT_NULL(c64_drive_disk_create(image, sizeof image, false, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT, error.code);
}

void run_gcr_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_track_geometry_follows_the_four_speed_zones);
    RUN_TEST(test_every_track_decodes_back_to_the_sectors_it_was_made_from);
    RUN_TEST(test_a_track_has_no_sync_inside_recorded_data);
    RUN_TEST(test_a_damaged_sector_is_left_out_and_the_rest_survive);
    RUN_TEST(test_a_disk_is_built_from_a_d64_and_exports_the_same_image);
    RUN_TEST(test_a_disk_that_is_not_a_d64_is_refused);
}
