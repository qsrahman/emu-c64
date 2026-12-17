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
    run_via_tests();
    run_drive_tests();
    run_gcr_tests();
    run_sid_tests();
    run_video_tests();
    run_d64_tests();
    run_t64_tests();
    run_port6510_tests();
    run_state_tests();
    run_debug_tests();
    return UNITY_END();
}
