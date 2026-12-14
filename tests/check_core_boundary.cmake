cmake_minimum_required(VERSION 3.21) # IN_LIST

# The core is portable ISO C: no Apple headers, no filesystem access, no other languages.
set(core ${SOURCE_DIR}/Packages/C64Core/Sources/C64Core)
# Allowing only ISO C headers keeps out every platform header, not just the ones listed somewhere.
set(iso "assert|complex|ctype|errno|fenv|float|inttypes|iso646|limits|locale|math|setjmp|signal")
string(APPEND iso "|stdalign|stdarg|stdatomic|stdbool|stddef|stdint|stdio|stdlib|stdnoreturn")
string(APPEND iso "|string|tgmath|threads|time|uchar|wchar|wctype")
set(host "fopen|freopen|remove|rename|tmpfile|tmpnam|getenv|system")

file(GLOB_RECURSE files ${core}/*.[ch])
foreach(file IN LISTS files)
    file(STRINGS ${file} includes REGEX "^[ \t]*#[ \t]*(include|import)[ \t]*<")
    foreach(include IN LISTS includes)
        if(NOT include MATCHES "<(${iso})\\.h>")
            message(SEND_ERROR "${file} includes a header that is not ISO C: ${include}")
        endif()
    endforeach()
    file(STRINGS ${file} hits REGEX "(^|[^A-Za-z0-9_.>])(${host})[ \t]*\\(")
    if(hits)
        message(SEND_ERROR "${file} reaches the filesystem or environment: ${hits}")
    endif()
endforeach()

file(GLOB_RECURSE not_c
    ${core}/*.cpp ${core}/*.cc ${core}/*.cxx ${core}/*.hpp ${core}/*.hh
    ${core}/*.m ${core}/*.mm ${core}/*.swift
    ${SOURCE_DIR}/macos/*.cpp ${SOURCE_DIR}/macos/*.m ${SOURCE_DIR}/macos/*.mm
    ${SOURCE_DIR}/tests/*.cpp)
if(not_c)
    message(SEND_ERROR "files in a forbidden language: ${not_c}")
endif()

# Hardware components stay independent: each includes only the public headers, core/ and itself.
# Every directory is checked unless listed here as one that combines components. The machine,
# state and debugger modules belong in this list when they arrive.
set(may_combine include machine)
file(GLOB directories RELATIVE ${core} ${core}/*)
foreach(component IN LISTS directories)
    if(NOT IS_DIRECTORY ${core}/${component} OR component IN_LIST may_combine)
        continue()
    endif()
    file(GLOB_RECURSE files ${core}/${component}/*.[ch])
    foreach(file IN LISTS files)
        file(STRINGS ${file} includes REGEX "^[ \t]*#[ \t]*include[ \t]*\"")
        foreach(include IN LISTS includes)
            if(NOT include MATCHES "\"((core|${component})/|c64_[a-z0-9_]+\\.h|C64Core\\.h)")
                message(SEND_ERROR "${file} depends on another component: ${include}")
            endif()
        endforeach()
    endforeach()
endforeach()
file(STRINGS ${core}/cpu/cpu6502.c cpu REGEX "#[ \t]*include.*port6510")
file(STRINGS ${core}/cpu/port6510.c port REGEX "#[ \t]*include.*cpu6502")
if(cpu OR port)
    message(SEND_ERROR "the CPU and the processor port must not depend on each other")
endif()
