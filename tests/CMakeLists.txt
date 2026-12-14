# Unity is vendored (third_party/README.md) and built without the first-party warning flags.
add_library(c64_unity STATIC ${PROJECT_SOURCE_DIR}/third_party/unity/unity.c)
target_include_directories(c64_unity SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/unity)

add_executable(c64_core_tests unit/test_main.c)
target_link_libraries(c64_core_tests PRIVATE c64_core c64_unity)
c64_target_defaults(c64_core_tests)

add_test(NAME c64_core_tests COMMAND c64_core_tests)
add_test(NAME core_boundary
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_core_boundary.cmake)
