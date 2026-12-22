/* D64 parsing, against images built here. */
#include <stdlib.h>
#include <string.h>

#include "C64Core.h"
#include "suites.h"
#include "unity.h"

#define IMAGE_SIZE 174848u
#define ERROR_TABLE_SIZE 683u

#define EXTENDED_SIZE 196608u
#define EXTENDED_ERROR_TABLE_SIZE 768u

#define LARGEST_SIZE 205312u /* 42 tracks, 802 sectors */

static uint8_t image[LARGEST_SIZE + 802u];
static C64Disk* disk;
static C64Error error;

static size_t offset_of(unsigned track, unsigned sector) {
    size_t block = sector;
    for (unsigned t = 1; t < track; t++) {
        block += t <= 17 ? 21 : t <= 24 ? 19 : t <= 30 ? 18 : 17;
    }
    return block * 256;
}

static uint8_t* at(unsigned track, unsigned sector) {
    return image + offset_of(track, sector);
}

static void set_entry(unsigned slot, uint8_t type, unsigned track, unsigned sector,
                      const char* name, unsigned blocks) {
    uint8_t* entry = at(18, 1) + slot * 32;
    entry[2] = type;
    entry[3] = (uint8_t)track;
    entry[4] = (uint8_t)sector;
    memset(entry + 5, 0xA0, 16);
    memcpy(entry + 5, name, strlen(name));
    entry[30] = (uint8_t)blocks;
    entry[31] = (uint8_t)(blocks >> 8);
}

/* A disk named TEST with a two-sector PRG, a deleted slot and a locked one-sector SEQ. */
static void build(void) {
    memset(image, 0, sizeof image);
    memset(image + IMAGE_SIZE, 1, ERROR_TABLE_SIZE);
    for (unsigned track = 1; track <= 35; track++) {
        at(18, 0)[4 * track] = 2;
    }
    memset(at(18, 0) + 0x90, 0xA0, 27);
    memcpy(at(18, 0) + 0x90, "TEST", 4);
    memcpy(at(18, 0) + 0xA2,
           "AB\xA0"
           "2A",
           5);
    at(18, 1)[1] = 0xFF;
    set_entry(0, 0x82, 17, 0, "GAME", 2);
    set_entry(2, 0xC1, 19, 3, "NOTES", 1);
    at(17, 0)[0] = 17;
    at(17, 0)[1] = 10;
    for (unsigned i = 2; i < 256; i++) {
        at(17, 0)[i] = (uint8_t)i;
    }
    at(17, 10)[1] = 4; /* the last byte used is 4: three bytes */
    memcpy(at(17, 10) + 2, "xyz", 3);
    at(19, 3)[1] = 1; /* an empty file */
}

static void open_disk(size_t length) {
    c64_disk_close(disk);
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_disk_open(image, length, &disk, &error),
                                  error.message);
}

static void close_disk(void) {
    c64_disk_close(disk);
    disk = NULL;
}

static void test_directory_and_file(void) {
    static uint8_t file[1024];
    C64DiskInfo info;
    C64DiskEntry entry;
    size_t length;

    build();
    open_disk(IMAGE_SIZE);
    c64_disk_get_info(disk, &info);
    TEST_ASSERT_EQUAL_MEMORY("TEST\xA0", info.name, 5);
    TEST_ASSERT_EQUAL_MEMORY(
        "AB\xA0"
        "2A",
        info.id, 5);
    TEST_ASSERT_EQUAL_UINT(68, info.blocks_free); /* 34 tracks: 18 does not count */
    TEST_ASSERT_EQUAL_UINT(2, info.file_count);
    TEST_ASSERT_FALSE(info.directory_broken);

    TEST_ASSERT_TRUE(c64_disk_get_entry(disk, 0, &entry));
    TEST_ASSERT_EQUAL_MEMORY("GAME\xA0", entry.name, 5);
    TEST_ASSERT_EQUAL_INT(C64_FILE_PRG, entry.type);
    TEST_ASSERT_TRUE(entry.closed);
    TEST_ASSERT_FALSE(entry.locked);
    TEST_ASSERT_EQUAL_UINT(2, entry.blocks);
    TEST_ASSERT_TRUE(c64_disk_get_entry(disk, 1, &entry));
    TEST_ASSERT_EQUAL_INT(C64_FILE_SEQ, entry.type);
    TEST_ASSERT_TRUE(entry.locked);
    TEST_ASSERT_FALSE(c64_disk_get_entry(disk, 2, &entry));

    memset(image, 0, sizeof image); /* the disk has its own copy */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_disk_read_file(disk, 0, NULL, 0, &length, &error));
    TEST_ASSERT_EQUAL_size_t(257, length);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_disk_read_file(disk, 0, file, sizeof file, &length, &error));
    TEST_ASSERT_EQUAL_HEX8(2, file[0]);
    TEST_ASSERT_EQUAL_HEX8(255, file[253]);
    TEST_ASSERT_EQUAL_MEMORY("xyz", file + 254, 3);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_disk_read_file(disk, 1, file, sizeof file, &length, &error));
    TEST_ASSERT_EQUAL_size_t(0, length);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_disk_read_file(disk, 0, file, 256, &length, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_disk_read_file(disk, 2, file, sizeof file, &length, &error));
    close_disk();
}

static void test_wrong_sizes(void) {
    static const size_t sizes[] = { 0,
                                    1,
                                    IMAGE_SIZE - 1,
                                    IMAGE_SIZE + 1,
                                    IMAGE_SIZE + ERROR_TABLE_SIZE - 1,
                                    EXTENDED_SIZE - 1,
                                    EXTENDED_SIZE + 1 };
    build();
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                              c64_disk_open(image, sizes[i], &disk, &error));
        TEST_ASSERT_NULL(disk);
    }
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_disk_open(NULL, IMAGE_SIZE, &disk, &error));
    c64_disk_close(NULL);
}

static void expect_bad_file(C64Result expected) {
    static uint8_t file[1024];
    size_t length = 99;

    TEST_ASSERT_EQUAL_INT(expected,
                          c64_disk_read_file(disk, 0, file, sizeof file, &length, &error));
    TEST_ASSERT_EQUAL_size_t(0, length);
}

static void test_damaged_chains(void) {
    static const uint8_t links[][2] = {
        { 36, 0 },  /* no such track */
        { 17, 21 }, /* no such sector */
        { 17, 0 },  /* a loop */
        { 0, 0 },   /* a last sector with no length */
    };
    for (size_t i = 0; i < sizeof links / sizeof links[0]; i++) {
        build();
        memcpy(at(17, 10), links[i], 2);
        open_disk(IMAGE_SIZE);
        expect_bad_file(C64_RESULT_UNSUPPORTED_FORMAT);
    }
    close_disk();
}

static void test_damaged_directory(void) {
    C64DiskInfo info;

    build();
    at(18, 1)[0] = 18;
    at(18, 1)[1] = 1; /* points at itself */
    open_disk(IMAGE_SIZE);
    c64_disk_get_info(disk, &info);
    TEST_ASSERT_TRUE(info.directory_broken);
    TEST_ASSERT_EQUAL_UINT(2, info.file_count);
    close_disk();
}

static void test_error_table(void) {
    C64DiskInfo info;

    build();
    image[IMAGE_SIZE + offset_of(17, 10) / 256] = 5; /* a data checksum error */
    open_disk(IMAGE_SIZE + ERROR_TABLE_SIZE);
    c64_disk_get_info(disk, &info);
    TEST_ASSERT_TRUE(info.has_error_table);
    expect_bad_file(C64_RESULT_IO_ERROR);
    close_disk();
}

/* A file whose chain runs into track 40 is read from a 40-track image, and refused from a 35-track
 * one. */
static void test_forty_tracks(void) {
    static const size_t sizes[] = { EXTENDED_SIZE, EXTENDED_SIZE + EXTENDED_ERROR_TABLE_SIZE };
    uint8_t file[4];
    size_t length;
    C64DiskInfo info;

    for (unsigned i = 0; i < 2; i++) {
        build();
        memset(image + IMAGE_SIZE, 0, sizeof image - IMAGE_SIZE);
        memset(image + EXTENDED_SIZE, 1, EXTENDED_ERROR_TABLE_SIZE);
        set_entry(0, 0x82, 40, 16, "FAR", 1); /* the last sector there is */
        at(40, 16)[1] = 3;
        memcpy(at(40, 16) + 2, "hi", 2);
        open_disk(sizes[i]);
        TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                              c64_disk_read_file(disk, 0, file, sizeof file, &length, &error));
        TEST_ASSERT_EQUAL_UINT(2, length);
        TEST_ASSERT_EQUAL_MEMORY("hi", file, 2);
        c64_disk_get_info(disk, &info);
        TEST_ASSERT_EQUAL_UINT(34 * 2, info.blocks_free);
        TEST_ASSERT_EQUAL(i == 1, info.has_error_table);
        close_disk();
    }
    build();
    set_entry(0, 0x82, 40, 16, "FAR", 1);
    open_disk(IMAGE_SIZE);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_disk_read_file(disk, 0, file, sizeof file, &length, &error));
    close_disk();
}

/* Random damage must never reach outside the image; the sanitizer build checks that. */
static void test_forty_one_and_forty_two_tracks(void) {
    static const size_t sizes[] = { 200960, 200960 + 785, LARGEST_SIZE, LARGEST_SIZE + 802 };

    for (unsigned i = 0; i < 4; i++) {
        build();
        open_disk(sizes[i]);
        close_disk();
    }
}

static void test_random_damage(void) {
    static uint8_t file[683 * 254];
    uint32_t random = 1;

    for (unsigned round = 0; round < 300; round++) {
        build();
        for (unsigned i = 0; i < 400; i++) {
            random = random * 1664525u + 1013904223u;
            /* Mostly the directory track and the files, where the links are. */
            const size_t where = (random >> 3) % (21 * 256) + offset_of(i % 3 == 0 ? 17 : 18, 0);
            image[where] = (uint8_t)(random >> 24) % (i % 2 == 0 ? 36 : 255);
        }
        open_disk(IMAGE_SIZE);
        C64DiskEntry entry;
        for (unsigned index = 0; c64_disk_get_entry(disk, index, &entry); index++) {
            size_t length;
            (void)c64_disk_read_file(disk, index, file, sizeof file, &length, &error);
        }
    }
    close_disk();
}

static void test_a_blank_disk_is_an_empty_formatted_d64(void) {
    static uint8_t blank[C64_DISK_BLANK_SIZE];
    C64DiskInfo info;
    C64DiskEntry entry;

    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_disk_create_blank("my disk", "ab", blank, sizeof blank, &error));
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_disk_open(blank, sizeof blank, &disk, &error),
                                  error.message);
    c64_disk_get_info(disk, &info);
    TEST_ASSERT_EQUAL_MEMORY("MY DISK", info.name, 7);
    TEST_ASSERT_EQUAL_MEMORY("AB", info.id, 2);
    TEST_ASSERT_EQUAL_UINT(664, info.blocks_free);
    TEST_ASSERT_FALSE(c64_disk_get_entry(disk, 0, &entry));
    TEST_ASSERT_EQUAL_HEX8('A', blank[offset_of(18, 0) + 0xA2]);
    TEST_ASSERT_EQUAL_HEX8('B', blank[offset_of(18, 0) + 0xA3]);
    TEST_ASSERT_EQUAL_HEX8(0xFC, blank[offset_of(18, 0) + 4 * 18 + 1]);
    TEST_ASSERT_EQUAL_HEX8(17, blank[offset_of(18, 0) + 4 * 18]);
}

static void test_a_blank_disk_needs_a_two_character_id_and_room(void) {
    static uint8_t blank[C64_DISK_BLANK_SIZE];

    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_disk_create_blank("x", "a", blank, sizeof blank, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_disk_create_blank("x", "ab", blank, sizeof blank - 1, &error));
}

void run_d64_tests(void) {
    RUN_TEST(test_a_blank_disk_is_an_empty_formatted_d64);
    RUN_TEST(test_a_blank_disk_needs_a_two_character_id_and_room);
    RUN_TEST(test_directory_and_file);
    RUN_TEST(test_wrong_sizes);
    RUN_TEST(test_damaged_chains);
    RUN_TEST(test_damaged_directory);
    RUN_TEST(test_error_table);
    RUN_TEST(test_forty_tracks);
    RUN_TEST(test_forty_one_and_forty_two_tracks);
    RUN_TEST(test_random_damage);
}
