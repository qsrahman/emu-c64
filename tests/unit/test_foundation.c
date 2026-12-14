#include <string.h>

#include "C64Core.h"
#include "core/error.h"
#include "suites.h"
#include "unity.h"

static void test_library_matches_header_api_version(void) {
    TEST_ASSERT_EQUAL_UINT32(C64_CORE_API_VERSION, c64_core_api_version());
}

static void test_version_string(void) {
    TEST_ASSERT_EQUAL_STRING(C64_CORE_VERSION, c64_core_version_string());
}

static void test_core_was_built_as_c17(void) {
    TEST_ASSERT_EQUAL_INT64(201710L, c64_core_c_standard());
}

static void test_error_message_is_truncated(void) {
    C64Error error = { 0 };
    char long_text[600];

    memset(long_text, 'x', sizeof long_text - 1);
    long_text[sizeof long_text - 1] = '\0';
    TEST_ASSERT_EQUAL_INT(C64_RESULT_IO_ERROR,
                          c64_error_set(&error, C64_RESULT_IO_ERROR, "%s", long_text));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_IO_ERROR, error.code);
    TEST_ASSERT_EQUAL_size_t(sizeof error.message - 1, strlen(error.message));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_IO_ERROR, c64_error_set(NULL, C64_RESULT_IO_ERROR, "ignored"));
}

void run_foundation_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_library_matches_header_api_version);
    RUN_TEST(test_version_string);
    RUN_TEST(test_core_was_built_as_c17);
    RUN_TEST(test_error_message_is_truncated);
}
