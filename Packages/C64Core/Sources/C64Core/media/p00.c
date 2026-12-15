/* PC64's container: see docs/media-formats.md. */
#include <string.h>

#include "C64Core.h"
#include "core/error.h"

C64Result c64_p00_inspect(const void* bytes, size_t length, uint8_t name[16], C64Error* error) {
    const uint8_t* data = bytes;

    if (data == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no P00 file given");
    }
    if (length <= C64_P00_HEADER_SIZE || memcmp(data, "C64File", 8) != 0) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "not a P00 file: it has no C64File header");
    }
    if (name != NULL) {
        memcpy(name, data + 8, 16);
    }
    return C64_RESULT_OK;
}
