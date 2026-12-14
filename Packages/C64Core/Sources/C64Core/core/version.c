#include "C64Core.h"

/* Fails the build, in CMake and SwiftPM alike, if the core stops being strict C17. */
#if __STDC_VERSION__ != 201710L
#error "the core must be compiled as C17"
#endif
#if defined(__GNUC__) && !defined(__STRICT_ANSI__)
#error "the core must be compiled without language extensions (-std=c17, not -std=gnu17)"
#endif

uint32_t c64_core_api_version(void) {
    return C64_CORE_API_VERSION;
}

const char* c64_core_version_string(void) {
    return C64_CORE_VERSION;
}

long c64_core_c_standard(void) {
    return __STDC_VERSION__;
}
