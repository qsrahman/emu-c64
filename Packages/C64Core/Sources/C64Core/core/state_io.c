#include "core/state_io.h"

#include <math.h>
#include <string.h>

void c64_state_writer_init(C64StateWriter* writer, uint8_t* data, size_t capacity) {
    *writer = (C64StateWriter){ .data = data, .capacity = data != NULL ? capacity : 0 };
}

void c64_state_put_bytes(C64StateWriter* writer, const void* bytes, size_t length) {
    if (writer->data != NULL && !writer->overflow && length <= writer->capacity - writer->size) {
        memcpy(writer->data + writer->size, bytes, length);
    } else if (writer->data != NULL) {
        writer->overflow = true;
    }
    writer->size += length;
}

void c64_state_put_u8(C64StateWriter* writer, uint8_t value) {
    c64_state_put_bytes(writer, &value, 1);
}

void c64_state_put_u16(C64StateWriter* writer, uint16_t value) {
    const uint8_t bytes[2] = { (uint8_t)value, (uint8_t)(value >> 8) };
    c64_state_put_bytes(writer, bytes, sizeof bytes);
}

void c64_state_put_u32(C64StateWriter* writer, uint32_t value) {
    const uint8_t bytes[4] = { (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                               (uint8_t)(value >> 24) };
    c64_state_put_bytes(writer, bytes, sizeof bytes);
}

void c64_state_put_u64(C64StateWriter* writer, uint64_t value) {
    c64_state_put_u32(writer, (uint32_t)value);
    c64_state_put_u32(writer, (uint32_t)(value >> 32));
}

void c64_state_put_bool(C64StateWriter* writer, bool value) {
    c64_state_put_u8(writer, value ? 1u : 0u);
}

void c64_state_put_f32(C64StateWriter* writer, float value) {
    uint32_t bits;

    _Static_assert(sizeof bits == sizeof value, "a float is 32 bits");
    memcpy(&bits, &value, sizeof bits);
    c64_state_put_u32(writer, bits);
}

void c64_state_patch_u32(C64StateWriter* writer, size_t offset, uint32_t value) {
    if (writer->data != NULL && !writer->overflow && offset <= writer->size &&
        writer->size - offset >= 4) {
        const uint8_t bytes[4] = { (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                                   (uint8_t)(value >> 24) };
        memcpy(writer->data + offset, bytes, sizeof bytes);
    }
}

void c64_state_reader_init(C64StateReader* reader, const void* data, size_t size) {
    *reader = (C64StateReader){ .data = data, .size = size };
}

void c64_state_get_bytes(C64StateReader* reader, void* out, size_t length) {
    if (reader->error || length > reader->size - reader->position) {
        reader->error = true;
        memset(out, 0, length);
        return;
    }
    memcpy(out, reader->data + reader->position, length);
    reader->position += length;
}

uint8_t c64_state_get_u8(C64StateReader* reader) {
    uint8_t value;

    c64_state_get_bytes(reader, &value, 1);
    return value;
}

uint16_t c64_state_get_u16(C64StateReader* reader) {
    uint8_t bytes[2];

    c64_state_get_bytes(reader, bytes, sizeof bytes);
    return (uint16_t)(bytes[0] | (bytes[1] << 8));
}

uint32_t c64_state_get_u32(C64StateReader* reader) {
    uint8_t bytes[4];

    c64_state_get_bytes(reader, bytes, sizeof bytes);
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

uint64_t c64_state_get_u64(C64StateReader* reader) {
    const uint64_t low = c64_state_get_u32(reader);
    const uint64_t high = c64_state_get_u32(reader);

    return low | (high << 32);
}

uint8_t c64_state_get_u8_max(C64StateReader* reader, uint8_t max) {
    const uint8_t value = c64_state_get_u8(reader);

    if (value > max) {
        reader->error = true;
        return 0;
    }
    return value;
}

uint16_t c64_state_get_u16_max(C64StateReader* reader, uint16_t max) {
    const uint16_t value = c64_state_get_u16(reader);

    if (value > max) {
        reader->error = true;
        return 0;
    }
    return value;
}

uint32_t c64_state_get_u32_max(C64StateReader* reader, uint32_t max) {
    const uint32_t value = c64_state_get_u32(reader);

    if (value > max) {
        reader->error = true;
        return 0;
    }
    return value;
}

bool c64_state_get_bool(C64StateReader* reader) {
    return c64_state_get_u8_max(reader, 1) != 0;
}

float c64_state_get_f32(C64StateReader* reader, float limit) {
    const uint32_t bits = c64_state_get_u32(reader);
    float value;

    memcpy(&value, &bits, sizeof value);
    if (!isfinite(value) || fabsf(value) > limit) {
        reader->error = true;
        return 0.0f;
    }
    return value;
}

bool c64_state_reader_done(const C64StateReader* reader) {
    return !reader->error && reader->position == reader->size;
}

uint32_t c64_crc32(const void* data, size_t length) {
    const uint8_t* bytes = data;
    uint32_t crc = 0xFFFFFFFFu;

    for (size_t i = 0; i < length; i++) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}
