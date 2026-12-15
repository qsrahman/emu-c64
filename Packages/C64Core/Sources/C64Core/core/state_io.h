#ifndef C64_CORE_STATE_IO_H
#define C64_CORE_STATE_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reading and writing save-state bytes. Every value is written explicitly, little-endian, one
 * field at a time: nothing is copied from a struct, so layout, padding and pointers never reach a
 * file. Both sides are bounds-checked and never fail loudly: a writer counts what did not fit, and
 * a reader returns zeros after the first error and remembers it. */

typedef struct C64StateWriter {
    uint8_t* data; /* NULL only counts */
    size_t capacity;
    size_t size;   /* bytes written, or counted past capacity */
    bool overflow; /* something did not fit; the data is incomplete */
} C64StateWriter;

/* data may be NULL to measure how much would be written. */
void c64_state_writer_init(C64StateWriter* writer, uint8_t* data, size_t capacity);
void c64_state_put_u8(C64StateWriter* writer, uint8_t value);
void c64_state_put_u16(C64StateWriter* writer, uint16_t value);
void c64_state_put_u32(C64StateWriter* writer, uint32_t value);
void c64_state_put_u64(C64StateWriter* writer, uint64_t value);
void c64_state_put_bool(C64StateWriter* writer, bool value);
void c64_state_put_f32(C64StateWriter* writer, float value); /* its IEEE 754 bits */
void c64_state_put_bytes(C64StateWriter* writer, const void* bytes, size_t length);
/* Overwrites four bytes already written, for a length that is known only afterwards. */
void c64_state_patch_u32(C64StateWriter* writer, size_t offset, uint32_t value);

typedef struct C64StateReader {
    const uint8_t* data;
    size_t size;
    size_t position;
    bool error; /* a read went past the end, or a value was out of range */
} C64StateReader;

void c64_state_reader_init(C64StateReader* reader, const void* data, size_t size);
uint8_t c64_state_get_u8(C64StateReader* reader);
uint16_t c64_state_get_u16(C64StateReader* reader);
uint32_t c64_state_get_u32(C64StateReader* reader);
uint64_t c64_state_get_u64(C64StateReader* reader);
/* The next three set the error flag when the value is above max, and return 0. */
uint8_t c64_state_get_u8_max(C64StateReader* reader, uint8_t max);
uint16_t c64_state_get_u16_max(C64StateReader* reader, uint16_t max);
uint32_t c64_state_get_u32_max(C64StateReader* reader, uint32_t max);
/* Only 0 and 1 are valid. */
bool c64_state_get_bool(C64StateReader* reader);
/* NaN, infinity and magnitudes above limit set the error flag and return 0. */
float c64_state_get_f32(C64StateReader* reader, float limit);
void c64_state_get_bytes(C64StateReader* reader, void* out, size_t length);
/* True if nothing went wrong and every byte was read: sections have an exact size. */
bool c64_state_reader_done(const C64StateReader* reader);

/* CRC-32 (IEEE 802.3, as in zlib), over length bytes. */
uint32_t c64_crc32(const void* data, size_t length);

#endif
