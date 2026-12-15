#include "suites.h"
#include "unity.h"

void setUp(void) {}

void tearDown(void) {}

int main(void) {
    UNITY_BEGIN();
    run_foundation_tests();
    run_pla_tests();
    run_machine_tests();
    run_vicii_tests();
    run_cia_tests();
    run_sid_tests();
    run_video_tests();
    run_d64_tests();
    run_t64_tests();
    run_cpu_opcode_tests();
    run_cpu_behavior_tests();
    run_cpu_undocumented_tests();
    run_cpu_decimal_tests();
    return UNITY_END();
}
