#include "core/error.h"

#include <stdarg.h>
#include <stdio.h>

C64Result c64_error_set(C64Error* error, C64Result code, const char* format, ...) {
    if (error != NULL) {
        va_list arguments;
        error->code = code;
        va_start(arguments, format);
        (void)vsnprintf(error->message, sizeof error->message, format, arguments);
        va_end(arguments);
    }
    return code;
}
