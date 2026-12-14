#ifndef C64_CORE_PUBLIC_H
#define C64_CORE_PUBLIC_H

/* Public C API of the emulation core: shared types and build identification. The CPU and memory
 * are internal; a machine handle that owns them arrives in Phase 2. */

#include <stdint.h>

#include "c64_types.h"

/* Bumped on every incompatible change to this header. */
#define C64_CORE_API_VERSION 1u

/* The project's version. CMake reads it from here; scripts/validate-build-configs.sh checks that
 * the app's MARKETING_VERSION matches. */
#define C64_CORE_VERSION "0.1.0"

/* The API version the library was built with. Safe to call from any thread. */
uint32_t c64_core_api_version(void);

/* A static, NUL-terminated string such as "0.1.0". Owned by the library; safe from any thread. */
const char* c64_core_version_string(void);

/* __STDC_VERSION__ of the compiler that built the library, so tests can check that every build
 * path compiled it as C17. */
long c64_core_c_standard(void);

#endif
