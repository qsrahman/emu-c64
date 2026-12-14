# The core is portable ISO C: no Apple headers, no filesystem access, no other languages.
set(core ${SOURCE_DIR}/Packages/C64Core/Sources/C64Core)
set(apple "Foundation|CoreFoundation|CoreServices|CoreAudio|AudioToolbox|AVFoundation|AppKit|Cocoa|Metal|MetalKit|GameController|IOKit|dispatch|os|mach|TargetConditionals")

file(GLOB_RECURSE files ${core}/*.[ch])
foreach(file IN LISTS files)
    file(STRINGS ${file} hits REGEX "^[ \t]*#[ \t]*(include|import)[ \t]*<(${apple})[/.>]")
    if(hits)
        message(SEND_ERROR "${file} includes an Apple header: ${hits}")
    endif()
    file(STRINGS ${file} hits REGEX "^[ \t]*#[ \t]*include[ \t]*<(dirent|fcntl|unistd|sys/stat)\\.h>|fopen[ \t]*\\(")
    if(hits)
        message(SEND_ERROR "${file} accesses the filesystem: ${hits}")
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
# Only a machine may combine them.
foreach(component core cpu memory video audio io hardware peripherals media)
    file(GLOB_RECURSE files ${core}/${component}/*.[ch])
    foreach(file IN LISTS files)
        file(STRINGS ${file} includes REGEX "^#[ \t]*include[ \t]*\"")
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
