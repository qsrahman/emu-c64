#ifndef C64_CORE_ERROR_H
#define C64_CORE_ERROR_H

#include "c64_types.h"

/* Fills *error (if not NULL) and returns code, so failures can be `return c64_error_set(...)`.
 * The message is truncated to fit. Not for use in hardware hot paths. */
C64Result c64_error_set(C64Error* error, C64Result code, const char* format, ...);

#endif
