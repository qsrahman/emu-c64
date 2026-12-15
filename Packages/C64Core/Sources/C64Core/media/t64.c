/* The C64S tape archive: see docs/media-formats.md. */
#include <stdlib.h>
#include <string.h>

#include "C64Core.h"
#include "core/error.h"

#define HEADER_SIZE 64u
#define ENTRY_SIZE 32u
#define NORMAL_FILE 1u

typedef struct File {
    uint32_t slot;   /* where its directory entry is */
    uint32_t offset; /* where its data is */
    uint32_t length; /* 0 when the data is not inside the archive */
    uint16_t address;
} File;

struct C64T64 {
    uint8_t* data;
    File* files;
    size_t size;
    unsigned file_count;
};

static unsigned word_at(const uint8_t* bytes) {
    return bytes[0] | ((unsigned)bytes[1] << 8);
}

static int compare_offsets(const void* a, const void* b) {
    const uint32_t left = *(const uint32_t*)a;
    const uint32_t right = *(const uint32_t*)b;

    return left < right ? -1 : left > right;
}

/* The first of the sorted offsets past offset, or end. */
static uint32_t next_offset(const uint32_t* offsets, unsigned count, uint32_t offset,
                            uint32_t end) {
    unsigned low = 0;
    unsigned high = count;

    while (low < high) {
        const unsigned middle = low + (high - low) / 2;

        if (offsets[middle] > offset) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    return low < count && offsets[low] < end ? offsets[low] : end;
}

/* The recorded end address is wrong in many archives, so a file reaches to the next file's data.
 * The last one may have padding after it, so there the recorded length counts when it fits. */
static bool measure_files(C64T64* archive, size_t data_start) {
    uint32_t* offsets;

    if (archive->file_count == 0) {
        return true;
    }
    offsets = malloc(archive->file_count * sizeof *offsets);
    if (offsets == NULL) {
        return false;
    }
    for (unsigned i = 0; i < archive->file_count; i++) {
        offsets[i] = archive->files[i].offset;
    }
    qsort(offsets, archive->file_count, sizeof *offsets, compare_offsets);
    for (unsigned i = 0; i < archive->file_count; i++) {
        File* file = &archive->files[i];
        const uint32_t end = (uint32_t)archive->size;
        const uint32_t recorded =
            (uint16_t)(word_at(archive->data + file->slot + 4) - file->address);
        uint32_t next;

        if (file->offset < data_start || file->offset >= end) {
            continue;
        }
        next = next_offset(offsets, archive->file_count, file->offset, end);
        file->length = next - file->offset;
        if (next == end && recorded != 0 && recorded < file->length) {
            file->length = recorded;
        }
        if (file->length > 0x10000u - file->address) {
            file->length = 0x10000u - file->address;
        }
    }
    free(offsets);
    return true;
}

C64Result c64_t64_open(const void* bytes, size_t length, C64T64** out, C64Error* error) {
    const uint8_t* source = bytes;
    C64T64* archive;
    size_t slots;

    if (out == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no archive pointer");
    }
    *out = NULL;
    if (source == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no T64 file given");
    }
    if (length < HEADER_SIZE + ENTRY_SIZE || memcmp(source, "C64", 3) != 0) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "not a T64 file: it has no C64 header");
    }
    if (length > C64_T64_MAX_SIZE) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT, "the T64 file is over 16 MiB");
    }
    /* Some archives say they have no slots at all, and still hold a file in the first. */
    slots = word_at(source + 0x22);
    if (slots == 0) {
        slots = 1;
    }
    if (slots > (length - HEADER_SIZE) / ENTRY_SIZE) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "the T64 file is cut short inside its directory");
    }

    archive = calloc(1, sizeof *archive);
    if (archive != NULL) {
        archive->data = malloc(length);
        archive->files = calloc(slots, sizeof *archive->files);
    }
    if (archive == NULL || archive->data == NULL || archive->files == NULL) {
        c64_t64_close(archive);
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate the archive");
    }
    memcpy(archive->data, source, length);
    archive->size = length;
    /* The count of used slots is wrong too often to go by. */
    for (size_t i = 0; i < slots; i++) {
        const size_t slot = HEADER_SIZE + i * ENTRY_SIZE;
        const uint8_t* entry = archive->data + slot;

        if (entry[0] == NORMAL_FILE) {
            archive->files[archive->file_count++] =
                (File){ .slot = (uint32_t)slot,
                        .offset = word_at(entry + 8) | ((uint32_t)word_at(entry + 10) << 16),
                        .address = (uint16_t)word_at(entry + 2) };
        }
    }
    if (!measure_files(archive, HEADER_SIZE + slots * ENTRY_SIZE)) {
        c64_t64_close(archive);
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate the archive");
    }
    *out = archive;
    return C64_RESULT_OK;
}

void c64_t64_close(C64T64* archive) {
    if (archive != NULL) {
        free(archive->data);
        free(archive->files);
        free(archive);
    }
}

void c64_t64_get_info(const C64T64* archive, C64T64Info* out) {
    if (archive == NULL || out == NULL) {
        return;
    }
    out->file_count = archive->file_count;
    memcpy(out->name, archive->data + 0x28, C64_T64_NAME_SIZE);
}

bool c64_t64_get_entry(const C64T64* archive, unsigned index, C64T64Entry* out) {
    if (archive == NULL || out == NULL || index >= archive->file_count) {
        return false;
    }
    out->address = archive->files[index].address;
    out->length = archive->files[index].length;
    memcpy(out->name, archive->data + archive->files[index].slot + 16, C64_DISK_NAME_SIZE);
    return true;
}

C64Result c64_t64_read_file(const C64T64* archive, unsigned index, void* buffer, size_t capacity,
                            size_t* length, C64Error* error) {
    const File* file;
    uint8_t* target = buffer;

    if (archive == NULL || length == NULL || index >= archive->file_count) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no such file in the archive");
    }
    *length = 0;
    file = &archive->files[index];
    if (file->length == 0) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "the archive is damaged: the file's data is not inside it");
    }
    if (target != NULL) {
        if (capacity < file->length + 2u) {
            return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                                 "the buffer is too small for the file");
        }
        target[0] = (uint8_t)(file->address & 0xFFu);
        target[1] = (uint8_t)(file->address >> 8);
        memcpy(target + 2, archive->data + file->offset, file->length);
    }
    *length = file->length + 2u;
    return C64_RESULT_OK;
}
