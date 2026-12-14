#ifndef C64_MEDIA_PRG_H
#define C64_MEDIA_PRG_H

#include "C64Core.h"

/* The bytes to load from a PRG image, after its two-byte address. *data borrows from bytes. */
C64Result c64_prg_read(const void* bytes, size_t length, C64Program* out, const C64Byte** data,
                       C64Error* error);

#endif
