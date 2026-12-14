# Usage: cmake -DOUTPUT=<directory> [-DSOURCE=<6502_interrupt_test.a65>]
#        -P tests/external/build_interrupt_test.cmake
# Builds Klaus Dormann's interrupt test (GPL-3.0) into <directory>/interrupt.bin. The source is
# downloaded from a pinned commit unless SOURCE names a copy of it. Needs ca65 and ld65 (cc65).
cmake_minimum_required(VERSION 3.21)

if(NOT OUTPUT)
    message(FATAL_ERROR "pass -DOUTPUT=<directory>")
endif()
get_filename_component(OUTPUT "${OUTPUT}" ABSOLUTE)
set(sha256 3d794b23a1740e650483990a12f9aa8563b915b48668ae86f51076bee450ecf6)
find_program(CA65 ca65 REQUIRED)
find_program(LD65 ld65 REQUIRED)
find_program(SED sed REQUIRED)

if(NOT SOURCE)
    set(SOURCE ${OUTPUT}/6502_interrupt_test.a65)
    file(DOWNLOAD
        https://raw.githubusercontent.com/Klaus2m5/6502_65C02_functional_tests/7954e2dbb49c469ea286070bf46cdd71aeb29e4b/6502_interrupt_test.a65
        ${SOURCE} EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON STATUS status)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "download failed: ${status}")
    endif()
endif()
file(SHA256 ${SOURCE} actual)
if(NOT actual STREQUAL sha256)
    message(FATAL_ERROR "${SOURCE} is not the pinned version of the test")
endif()

file(MAKE_DIRECTORY ${OUTPUT})
execute_process(COMMAND ${SED} -E -f ${CMAKE_CURRENT_LIST_DIR}/as65_to_ca65.sed ${SOURCE}
    OUTPUT_VARIABLE assembly RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "converting the source to ca65 syntax failed")
endif()

# Two checks expect behavior the source itself says a real NMOS 6502 does not have: an NMI can
# take over a BRK. This CPU reproduces the chip, so they are replaced with two NOPs, the same
# size, which keeps every address. test_nmi_hijacks_brk covers the real behavior.
foreach(marker "lost an interrupt" "unexpected B-flag!")
    # Match no further than the marker: a ";" in a CMake list would split the entry.
    string(REGEX MATCHALL "${marker}" found "${assembly}")
    list(LENGTH found count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "expected one \"${marker}\" check, found ${count}")
    endif()
    set(before "${assembly}")
    string(REGEX REPLACE "trap_ne([ \t]+;${marker})" "nop\n        nop\\1" assembly "${assembly}")
    if(assembly STREQUAL before)
        message(FATAL_ERROR "the \"${marker}\" line is not the trap_ne check")
    endif()
endforeach()
file(WRITE ${OUTPUT}/interrupt.s "${assembly}")

execute_process(
    COMMAND ${CA65} --feature labels_without_colons -o ${OUTPUT}/interrupt.o ${OUTPUT}/interrupt.s
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "ca65 failed")
endif()
execute_process(
    COMMAND ${LD65} -C ${CMAKE_CURRENT_LIST_DIR}/interrupt.cfg -o ${OUTPUT}/interrupt.bin
        ${OUTPUT}/interrupt.o
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "ld65 failed")
endif()
