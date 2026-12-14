# Usage: cmake -DOUTPUT=<file> -P tests/external/fetch_klaus.cmake
# Downloads the prebuilt 6502 functional test (GPL-3.0) from a pinned commit.
cmake_minimum_required(VERSION 3.21)

if(NOT OUTPUT)
    message(FATAL_ERROR "pass -DOUTPUT=<file>")
endif()
file(DOWNLOAD
    https://raw.githubusercontent.com/Klaus2m5/6502_65C02_functional_tests/7954e2dbb49c469ea286070bf46cdd71aeb29e4b/bin_files/6502_functional_test.bin
    ${OUTPUT}
    EXPECTED_HASH SHA256=fa12bfc761e6f9057e4cc01a665a7b800ff01ae91f598af1e39a1201d01953fd
    TLS_VERIFY ON STATUS status)
list(GET status 0 code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "download failed: ${status}")
endif()
