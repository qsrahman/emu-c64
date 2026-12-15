cmake_minimum_required(VERSION 3.21)
# A standalone NMOS 6502 core: ISO C17, nothing else. Usable on its own (project() below) or with
# add_subdirectory from a parent project.
if(NOT CMAKE_PROJECT_NAME)
    project(m6502 LANGUAGES C)
endif()

# The same file set the SwiftPM target compiles (Package.swift): every .c file.
file(GLOB_RECURSE M6502_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Sources/M6502/*.c)

add_library(m6502 STATIC ${M6502_SOURCES})
target_include_directories(m6502 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Sources/M6502/include)
set_target_properties(m6502 PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
# The parent project's warning flags, when it has them.
if(COMMAND c64_target_defaults)
    c64_target_defaults(m6502)
endif()
