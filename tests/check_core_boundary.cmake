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
