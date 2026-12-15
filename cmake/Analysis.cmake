# Targets: format, format-check, analyze (Clang Static Analyzer), cppcheck.
# Each exists only when its tool does.
file(GLOB_RECURSE C64_FORMAT_FILES CONFIGURE_DEPENDS
    ${C64_CORE_DIR}/*.[ch] ${PROJECT_SOURCE_DIR}/Packages/M6502/Sources/M6502/*.[ch]
    ${PROJECT_SOURCE_DIR}/tests/*.[ch])

if(APPLE)
    execute_process(COMMAND xcrun --find clang-format
        OUTPUT_VARIABLE C64_XCODE_BIN OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    get_filename_component(C64_XCODE_BIN "${C64_XCODE_BIN}" DIRECTORY)
endif()
find_program(C64_CLANG_FORMAT clang-format HINTS ${C64_XCODE_BIN})
find_program(C64_CPPCHECK cppcheck)

if(C64_CLANG_FORMAT)
    add_custom_target(format
        COMMAND ${C64_CLANG_FORMAT} -i ${C64_FORMAT_FILES} VERBATIM)
    add_custom_target(format-check
        COMMAND ${C64_CLANG_FORMAT} --dry-run --Werror ${C64_FORMAT_FILES} VERBATIM)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    set(m6502_include ${PROJECT_SOURCE_DIR}/Packages/M6502/Sources/M6502/include)
    set(analyze_includes -I${C64_CORE_DIR}/include -I${C64_CORE_DIR} -I${m6502_include})
    if(APPLE AND CMAKE_OSX_SYSROOT)
        list(APPEND analyze_includes -isysroot ${CMAKE_OSX_SYSROOT})
    endif()
    set(analyze_commands)
    foreach(source IN LISTS C64_CORE_SOURCES M6502_SOURCES)
        list(APPEND analyze_commands COMMAND ${CMAKE_C_COMPILER} --analyze
            -Xclang -analyzer-werror -std=c17 ${analyze_includes}
            ${source} -o ${CMAKE_BINARY_DIR}/analyze.plist)
    endforeach()
    add_custom_target(analyze ${analyze_commands} VERBATIM)
endif()

if(C64_CPPCHECK)
    add_custom_target(cppcheck
        COMMAND ${C64_CPPCHECK} --enable=warning,style,performance,portability --std=c11
            -D__STDC_VERSION__=201710L --error-exitcode=1 --inline-suppr --suppress=missingIncludeSystem
            --suppress=unusedStructMember
            -I ${C64_CORE_DIR}/include -I ${C64_CORE_DIR} -I ${PROJECT_SOURCE_DIR}/Packages/M6502/Sources/M6502/include
            ${C64_CORE_DIR} ${PROJECT_SOURCE_DIR}/Packages/M6502/Sources/M6502
        VERBATIM)
endif()
