#include "media/prg.h"

#include "core/error.h"

/* Where BASIC keeps its program unless someone has moved it. */
#define BASIC_START 0x0801u

C64Result c64_prg_read(const void* bytes, size_t length, C64Program* out, const C64Byte** data,
                       C64Error* error) {
    const C64Byte* image = bytes;
    size_t payload;
    unsigned address;

    if (image == NULL || out == NULL || data == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no program given");
    }
    if (length < 3) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "not a PRG: it needs a two-byte load address and data, and has only "
                             "%zu bytes",
                             length);
    }
    address = image[0] | ((unsigned)image[1] << 8);
    payload = length - 2;
    if (payload > 0x10000u - address) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "not a PRG that fits in memory: loaded at $%04X it would pass $FFFF",
                             address);
    }
    *out = (C64Program){ .address = (C64Word)address,
                         .length = (uint32_t)payload,
                         /* Some load one byte early, to supply the zero BASIC wants there. */
                         .basic = address == BASIC_START ||
                                  (address == BASIC_START - 1 && image[2] == 0) };
    *data = image + 2;
    return C64_RESULT_OK;
}

C64Result c64_prg_inspect(const void* bytes, size_t length, C64Program* out, C64Error* error) {
    const C64Byte* data;
    return c64_prg_read(bytes, length, out, &data, error);
}
