cmake_minimum_required(VERSION 3.21)
# The version has one home, the public header.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/Packages/C64Core/Sources/C64Core/include/C64Core.h
    version_line REGEX "^#define C64_CORE_VERSION ")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" C64_VERSION "${version_line}")
project(emu-c64-core VERSION ${C64_VERSION} LANGUAGES C)

option(C64_WARNINGS_AS_ERRORS "Treat warnings in first-party code as errors" OFF)
option(C64_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
option(C64_THREAD_SANITIZE "Build with ThreadSanitizer" OFF)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(cmake/CompilerOptions.cmake)

if(C64_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()
# AddressSanitizer and ThreadSanitizer cannot be combined; the compiler says so if both are on.
if(C64_THREAD_SANITIZE)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()

# The CPU is a library of its own (Packages/M6502) that knows nothing of the C64.
add_subdirectory(Packages/M6502)

# The same file set the SwiftPM target compiles (Packages/C64Core/Package.swift): every .c file.
set(C64_CORE_DIR ${PROJECT_SOURCE_DIR}/Packages/C64Core/Sources/C64Core)
file(GLOB_RECURSE C64_CORE_SOURCES CONFIGURE_DEPENDS ${C64_CORE_DIR}/*.c)

add_library(c64_core STATIC ${C64_CORE_SOURCES})
target_include_directories(c64_core PUBLIC ${C64_CORE_DIR}/include PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_core)
target_link_libraries(c64_core PUBLIC m6502)
# The SID uses the math library, which is separate on some systems.
find_library(C64_LIBM m)
if(C64_LIBM)
    target_link_libraries(c64_core PUBLIC ${C64_LIBM})
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

include(cmake/Analysis.cmake)
