cmake_minimum_required(VERSION 3.21)
project(emu-c64-core VERSION 0.1.0 LANGUAGES C)

option(C64_WARNINGS_AS_ERRORS "Treat warnings in first-party code as errors" OFF)
option(C64_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(cmake/CompilerOptions.cmake)

if(C64_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# The same file set the SwiftPM target compiles (Packages/C64Core/Package.swift): every .c file.
set(C64_CORE_DIR ${PROJECT_SOURCE_DIR}/Packages/C64Core/Sources/C64Core)
file(GLOB_RECURSE C64_CORE_SOURCES CONFIGURE_DEPENDS ${C64_CORE_DIR}/*.c)

add_library(c64_core STATIC ${C64_CORE_SOURCES})
target_include_directories(c64_core PUBLIC ${C64_CORE_DIR}/include PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_core)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

include(cmake/Analysis.cmake)
