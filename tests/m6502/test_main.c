#include "suites.h"
#include "unity.h"

void setUp(void) {}

void tearDown(void) {}

int main(void) {
    UNITY_BEGIN();
    run_api_tests();
    run_snapshot_tests();
    run_opcode_tests();
    run_behavior_tests();
    run_undocumented_tests();
    run_decimal_tests();
    return UNITY_END();
}
