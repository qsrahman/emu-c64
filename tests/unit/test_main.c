#include "C64Core.h"
#include "unity.h"

void setUp(void) {}

void tearDown(void) {}

static void test_library_matches_header_api_version(void) {
    TEST_ASSERT_EQUAL_UINT32(C64_CORE_API_VERSION, c64_core_api_version());
}

static void test_version_string(void) {
    TEST_ASSERT_EQUAL_STRING("0.1.0", c64_core_version_string());
}

static void test_core_was_built_as_c17(void) {
    TEST_ASSERT_EQUAL_INT64(201710L, c64_core_c_standard());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_library_matches_header_api_version);
    RUN_TEST(test_version_string);
    RUN_TEST(test_core_was_built_as_c17);
    return UNITY_END();
}
