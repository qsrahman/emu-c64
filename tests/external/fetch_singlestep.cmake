# Usage: cmake -DOUTPUT=<directory> [-DBYTES=200000] -P tests/external/fetch_singlestep.cmake
# Downloads the first BYTES of each opcode file of SingleStepTests/65x02 (MIT), about 50 MB by
# default. The full set is over 1 GB.
cmake_minimum_required(VERSION 3.24) # file(DOWNLOAD ... RANGE_END)

if(NOT OUTPUT)
    message(FATAL_ERROR "pass -DOUTPUT=<directory>")
endif()
if(NOT BYTES)
    set(BYTES 200000)
endif()
math(EXPR last "${BYTES} - 1")
set(base https://raw.githubusercontent.com/SingleStepTests/65x02/2f6980a2d95757486c7bee24355c360e40e2a224/6502/v1)

# Files already fetched are kept, so an interrupted run can be repeated. A download goes to a
# temporary name first so a failed one is never mistaken for a complete file.
function(fetch name)
    if(EXISTS ${OUTPUT}/${name})
        return()
    endif()
    foreach(attempt RANGE 1 4)
        file(DOWNLOAD ${base}/${name} ${OUTPUT}/${name}.part
            RANGE_START 0 RANGE_END ${last} INACTIVITY_TIMEOUT 30 TLS_VERIFY ON STATUS status)
        list(GET status 0 code)
        if(code EQUAL 0)
            file(RENAME ${OUTPUT}/${name}.part ${OUTPUT}/${name})
            return()
        endif()
        message(STATUS "${name}: attempt ${attempt} failed: ${status}")
    endforeach()
    message(FATAL_ERROR "download of ${name} failed; run the script again to resume")
endfunction()

set(digits 0 1 2 3 4 5 6 7 8 9 a b c d e f)
foreach(high IN LISTS digits)
    message(STATUS "fetching ${high}0-${high}f")
    foreach(low IN LISTS digits)
        fetch(${high}${low}.json)
    endforeach()
endforeach()
