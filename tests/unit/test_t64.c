/* T64 and P00 parsing, against files built here. */
#include <string.h>

#include "C64Core.h"
#include "suites.h"
#include "unity.h"

/* Three slots, so the data starts at 160. */
#define DATA_START 160u
#define SIZE (DATA_START + 16u)

static uint8_t image[SIZE];
static C64T64* archive;
static C64Error error;

static void put_word(size_t at, unsigned value) {
    image[at] = (uint8_t)value;
    image[at + 1] = (uint8_t)(value >> 8);
}

static void set_entry(unsigned slot, unsigned type, unsigned address, unsigned end, unsigned offset,
                      const char* name) {
    const size_t at = 64 + slot * 32;
    image[at] = (uint8_t)type;
    image[at + 1] = 0x82;
    put_word(at + 2, address);
    put_word(at + 4, end);
    put_word(at + 8, offset);
    memset(image + at + 16, ' ', 16);
    memcpy(image + at + 16, name, strlen(name));
}

/* ONE has a wrong end address; TWO is followed by four bytes of padding. */
static void build(void) {
    memset(image, 0, sizeof image);
    memcpy(image, "C64 tape image file", 19);
    put_word(0x22, 3);
    memcpy(image + 0x28, "ARCHIVE                 ", 24);
    set_entry(0, 1, 0x0801, 0xC3C6, DATA_START, "ONE");
    set_entry(2, 1, 0xC000, 0xC004, DATA_START + 8, "TWO");
    memcpy(image + DATA_START, "abcdefghWXYZ....", 16);
}

static void open_archive(void) {
    c64_t64_close(archive);
    TEST_ASSERT_EQUAL_INT_MESSAGE(C64_RESULT_OK, c64_t64_open(image, SIZE, &archive, &error),
                                  error.message);
}

static void close_archive(void) {
    c64_t64_close(archive);
    archive = NULL;
}

static void test_listing_and_reading(void) {
    C64T64Info info;
    C64T64Entry entry;
    uint8_t file[32];
    size_t length;

    build();
    open_archive();
    memset(image, 0, sizeof image); /* the archive has its own copy */
    c64_t64_get_info(archive, &info);
    TEST_ASSERT_EQUAL_UINT(2, info.file_count);
    TEST_ASSERT_EQUAL_MEMORY("ARCHIVE ", info.name, 8);
    TEST_ASSERT_TRUE(c64_t64_get_entry(archive, 0, &entry));
    TEST_ASSERT_EQUAL_MEMORY("ONE ", entry.name, 4);
    TEST_ASSERT_EQUAL_HEX16(0x0801, entry.address);
    TEST_ASSERT_EQUAL_size_t(8, entry.length);
    TEST_ASSERT_TRUE(c64_t64_get_entry(archive, 1, &entry));
    TEST_ASSERT_EQUAL_size_t(4, entry.length);
    TEST_ASSERT_FALSE(c64_t64_get_entry(archive, 2, &entry));

    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_t64_read_file(archive, 0, NULL, 0, &length, &error));
    TEST_ASSERT_EQUAL_size_t(10, length);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_t64_read_file(archive, 0, file, sizeof file, &length, &error));
    TEST_ASSERT_EQUAL_MEMORY(
        "\x01\x08"
        "abcdefgh",
        file, 10);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_t64_read_file(archive, 0, file, 9, &length, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT,
                          c64_t64_read_file(archive, 2, file, sizeof file, &length, &error));
    close_archive();
}

static void test_broken_headers(void) {
    C64T64Info info;

    build();
    put_word(0x22, 0); /* no slots: the first is still read */
    open_archive();
    c64_t64_get_info(archive, &info);
    TEST_ASSERT_EQUAL_UINT(1, info.file_count);
    close_archive();

    put_word(0x22, 0xFFFF);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_t64_open(image, SIZE, &archive, &error));
    build();
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT, c64_t64_open(image, 95, &archive, &error));
    image[0] = 'X';
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_t64_open(image, SIZE, &archive, &error));
    TEST_ASSERT_NULL(archive);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_t64_open(NULL, SIZE, &archive, &error));
    c64_t64_close(NULL);
}

static void test_data_outside_the_archive(void) {
    static const unsigned offsets[] = { 0, DATA_START - 1, SIZE, 0xFFFF };
    size_t length;

    for (size_t i = 0; i < sizeof offsets / sizeof offsets[0]; i++) {
        build();
        put_word(64 + 8, offsets[i]);
        open_archive();
        TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                              c64_t64_read_file(archive, 0, NULL, 0, &length, &error));
    }
    close_archive();
}

static void test_a_file_stops_at_the_top_of_memory(void) {
    C64T64Entry entry;

    build();
    put_word(64 + 2, 0xFFFD);
    open_archive();
    TEST_ASSERT_TRUE(c64_t64_get_entry(archive, 0, &entry));
    TEST_ASSERT_EQUAL_size_t(3, entry.length);
    close_archive();
}

/* Random damage must never reach outside the file; the sanitizer build checks that. */
static void test_random_t64_damage(void) {
    uint32_t random = 7;

    for (unsigned round = 0; round < 2000; round++) {
        build();
        for (unsigned i = 0; i < 8; i++) {
            random = random * 1664525u + 1013904223u;
            image[(random >> 3) % DATA_START] = (uint8_t)(random >> 24);
        }
        if (c64_t64_open(image, SIZE, &archive, &error) != C64_RESULT_OK) {
            continue;
        }
        C64T64Entry entry;
        for (unsigned index = 0; c64_t64_get_entry(archive, index, &entry); index++) {
            static uint8_t file[0x10002];
            size_t length;
            (void)c64_t64_read_file(archive, index, file, sizeof file, &length, &error);
        }
        close_archive();
    }
}

static void test_p00(void) {
    uint8_t file[29] = "C64File\0NAME";
    uint8_t name[16];

    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_p00_inspect(file, sizeof file, name, &error));
    TEST_ASSERT_EQUAL_MEMORY("NAME\0", name, 5);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_p00_inspect(file, sizeof file, NULL, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT, c64_p00_inspect(file, 26, name, &error));
    file[7] = 'x';
    TEST_ASSERT_EQUAL_INT(C64_RESULT_UNSUPPORTED_FORMAT,
                          c64_p00_inspect(file, sizeof file, name, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_p00_inspect(NULL, 40, name, &error));
}

void run_t64_tests(void) {
    RUN_TEST(test_listing_and_reading);
    RUN_TEST(test_broken_headers);
    RUN_TEST(test_data_outside_the_archive);
    RUN_TEST(test_a_file_stops_at_the_top_of_memory);
    RUN_TEST(test_random_t64_damage);
    RUN_TEST(test_p00);
}
