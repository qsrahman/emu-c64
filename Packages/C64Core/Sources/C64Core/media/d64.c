/* Layout from the CBM DOS documentation of the 1541: see docs/media-formats.md. */
#include <stdlib.h>
#include <string.h>

#include "C64Core.h"
#include "core/error.h"

#define SECTOR_SIZE 256u
#define TRACKS 35u /* the ones a 1541 formats, and the block map counts */
#define SECTORS 683u
#define IMAGE_SIZE (SECTORS * SECTOR_SIZE)
#define EXTENDED_TRACKS 40u
#define EXTENDED_SECTORS 768u /* five more tracks of 17 */
#define DIRECTORY_TRACK 18u
#define ENTRY_SIZE 32u
#define ENTRIES_PER_SECTOR (SECTOR_SIZE / ENTRY_SIZE)

struct C64Disk {
    unsigned tracks; /* 35 or 40 */
    uint8_t data[EXTENDED_SECTORS * SECTOR_SIZE];
    uint8_t errors[EXTENDED_SECTORS]; /* 1 is no error */
    bool has_error_table;
    bool directory_broken;
    unsigned file_count;
    uint32_t
        entries[EXTENDED_SECTORS * ENTRIES_PER_SECTOR]; /* where each file's entry starts in data */
};

static unsigned sectors_in(unsigned track) {
    return track <= 17 ? 21 : track <= 24 ? 19 : track <= 30 ? 18 : 17;
}

/* The sector's number counted from the start of the image, or -1 if the disk has no such one. */
static int block_of(const C64Disk* disk, unsigned track, unsigned sector) {
    unsigned block = 0;

    if (track < 1 || track > disk->tracks || sector >= sectors_in(track)) {
        return -1;
    }
    for (unsigned t = 1; t < track; t++) {
        block += sectors_in(t);
    }
    return (int)(block + sector);
}

/* Walks the directory's chain from 18/1, noting every entry that is not deleted. */
static void read_directory(C64Disk* disk) {
    bool visited[EXTENDED_SECTORS] = { false };
    unsigned track = DIRECTORY_TRACK;
    unsigned sector = 1;

    while (track != 0) {
        const int block = block_of(disk, track, sector);
        const uint8_t* bytes;

        if (block < 0 || visited[block]) {
            disk->directory_broken = true;
            return;
        }
        visited[block] = true;
        bytes = disk->data + (size_t)block * SECTOR_SIZE;
        for (unsigned i = 0; i < ENTRIES_PER_SECTOR; i++) {
            if (bytes[i * ENTRY_SIZE + 2] != 0) {
                disk->entries[disk->file_count++] =
                    (uint32_t)((size_t)block * SECTOR_SIZE + i * ENTRY_SIZE);
            }
        }
        track = bytes[0];
        sector = bytes[1];
    }
}

C64Result c64_disk_open(const void* bytes, size_t length, C64Disk** out, C64Error* error) {
    C64Disk* disk;

    if (out == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no disk pointer");
    }
    *out = NULL;
    if (bytes == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no disk image given");
    }
    const bool extended =
        length == EXTENDED_SECTORS * SECTOR_SIZE || length == EXTENDED_SECTORS * (SECTOR_SIZE + 1u);
    if (!extended && length != IMAGE_SIZE && length != IMAGE_SIZE + SECTORS) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "not a D64: it must be %u or %u bytes (35 or 40 tracks), or %u or %u "
                             "with error codes, and is %zu",
                             IMAGE_SIZE, EXTENDED_SECTORS * SECTOR_SIZE, IMAGE_SIZE + SECTORS,
                             EXTENDED_SECTORS * (SECTOR_SIZE + 1u), length);
    }
    disk = calloc(1, sizeof *disk);
    if (disk == NULL) {
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate the disk");
    }
    const size_t sectors = extended ? EXTENDED_SECTORS : SECTORS;
    disk->tracks = extended ? EXTENDED_TRACKS : TRACKS;
    memcpy(disk->data, bytes, sectors * SECTOR_SIZE);
    disk->has_error_table = length != sectors * SECTOR_SIZE;
    if (disk->has_error_table) {
        memcpy(disk->errors, (const uint8_t*)bytes + sectors * SECTOR_SIZE, sectors);
    }
    read_directory(disk);
    *out = disk;
    return C64_RESULT_OK;
}

void c64_disk_close(C64Disk* disk) {
    free(disk);
}

void c64_disk_get_info(const C64Disk* disk, C64DiskInfo* out) {
    const uint8_t* map;

    if (disk == NULL || out == NULL) {
        return;
    }
    map = disk->data + (size_t)block_of(disk, DIRECTORY_TRACK, 0) * SECTOR_SIZE;
    *out = (C64DiskInfo){ .file_count = disk->file_count,
                          .directory_broken = disk->directory_broken,
                          .has_error_table = disk->has_error_table };
    memcpy(out->name, map + 0x90, C64_DISK_NAME_SIZE);
    memcpy(out->id, map + 0xA2, C64_DISK_ID_SIZE);
    /* Four bytes a track, the first being its free sectors. DOS does not count track 18. Tracks
     * 36 to 40 are left out: the tools that use them keep their map in different places. */
    for (unsigned track = 1; track <= TRACKS; track++) {
        if (track != DIRECTORY_TRACK) {
            out->blocks_free += map[4 * track];
        }
    }
}

bool c64_disk_get_entry(const C64Disk* disk, unsigned index, C64DiskEntry* out) {
    const uint8_t* entry;
    unsigned type;

    if (disk == NULL || out == NULL || index >= disk->file_count) {
        return false;
    }
    entry = disk->data + disk->entries[index];
    type = entry[2] & 0x07u;
    *out = (C64DiskEntry){ .type = type < C64_FILE_UNKNOWN ? (C64FileType)type : C64_FILE_UNKNOWN,
                           .closed = (entry[2] & 0x80u) != 0,
                           .locked = (entry[2] & 0x40u) != 0,
                           .blocks = entry[30] | ((unsigned)entry[31] << 8) };
    memcpy(out->name, entry + 5, C64_DISK_NAME_SIZE);
    return true;
}

C64Result c64_disk_read_file(const C64Disk* disk, unsigned index, void* buffer, size_t capacity,
                             size_t* length, C64Error* error) {
    bool visited[EXTENDED_SECTORS] = { false };
    size_t total = 0;
    unsigned track;
    unsigned sector;

    if (disk == NULL || length == NULL || index >= disk->file_count) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no such file on the disk");
    }
    *length = 0;
    track = disk->data[disk->entries[index] + 3];
    sector = disk->data[disk->entries[index] + 4];
    for (;;) {
        const int block = block_of(disk, track, sector);
        const uint8_t* bytes;
        size_t count;

        if (block < 0) {
            return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                                 "the file is damaged: it points to track %u, sector %u, which "
                                 "the disk does not have",
                                 track, sector);
        }
        if (visited[block]) {
            return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                                 "the file is damaged: its sectors form a loop at track %u, "
                                 "sector %u",
                                 track, sector);
        }
        visited[block] = true;
        /* 0 and 1 both mean the sector reads cleanly. */
        if (disk->has_error_table && disk->errors[block] > 1) {
            return c64_error_set(error, C64_RESULT_IO_ERROR,
                                 "the image marks track %u, sector %u as unreadable (code %u)",
                                 track, sector, disk->errors[block]);
        }
        bytes = disk->data + (size_t)block * SECTOR_SIZE;
        track = bytes[0];
        sector = bytes[1];
        /* In the last sector the link's second byte is the index of the last byte used. */
        if (track == 0 && sector == 0) {
            return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                                 "the file is damaged: its last sector has no length");
        }
        count = track != 0 ? SECTOR_SIZE - 2u : sector - 1u;
        if (buffer != NULL) {
            if (count > capacity - total) {
                return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                                     "the buffer is too small for the file");
            }
            memcpy((uint8_t*)buffer + total, bytes + 2, count);
        }
        total += count;
        if (track == 0) {
            break;
        }
    }
    *length = total;
    return C64_RESULT_OK;
}
