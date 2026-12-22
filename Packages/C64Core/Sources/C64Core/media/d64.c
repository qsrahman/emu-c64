/* Layout from the CBM DOS documentation of the 1541: see docs/media-formats.md. */
#include <stdlib.h>
#include <string.h>

#include "C64Core.h"
#include "core/error.h"

#define SECTOR_SIZE 256u
#define TRACKS 35u /* the ones a 1541 formats, and the block map counts */
#define SECTORS 683u
#define IMAGE_SIZE (SECTORS * SECTOR_SIZE)
#define EXTENDED_TRACKS 40u /* 41 and 42 are used too */
#define MAX_TRACKS 42u
#define MAX_SECTORS 802u /* seven more tracks of 17 */
#define DIRECTORY_TRACK 18u
#define ENTRY_SIZE 32u
#define ENTRIES_PER_SECTOR (SECTOR_SIZE / ENTRY_SIZE)

struct C64Disk {
    unsigned tracks; /* 35, or 40 to 42 */
    uint8_t data[MAX_SECTORS * SECTOR_SIZE];
    uint8_t errors[MAX_SECTORS]; /* 1 is no error */
    bool has_error_table;
    bool directory_broken;
    unsigned file_count;
    uint32_t
        entries[MAX_SECTORS * ENTRIES_PER_SECTOR]; /* where each file's entry starts in data */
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
    bool visited[MAX_SECTORS] = { false };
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
    unsigned tracks = 0;
    size_t sectors = 0;
    for (unsigned count = TRACKS; count <= MAX_TRACKS && tracks == 0; count++) {
        const size_t held = SECTORS + 17u * (size_t)(count - TRACKS);

        if ((count == TRACKS || count >= EXTENDED_TRACKS) &&
            (length == held * SECTOR_SIZE || length == held * (SECTOR_SIZE + 1u))) {
            tracks = count;
            sectors = held;
        }
    }
    if (tracks == 0) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "not a D64: it must have 35, or 40 to 42 tracks, with or without "
                             "error codes, and is %zu bytes",
                             length);
    }
    disk = calloc(1, sizeof *disk);
    if (disk == NULL) {
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate the disk");
    }
    disk->tracks = tracks;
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
    bool visited[MAX_SECTORS] = { false };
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

/* ---- an empty disk ---- */

static size_t blank_offset(unsigned track, unsigned sector) {
    unsigned block = sector;

    for (unsigned t = 1; t < track; t++) {
        block += sectors_in(t);
    }
    return (size_t)block * 256u;
}

static uint8_t petscii_of(char c) {
    if (c >= 'a' && c <= 'z') {
        return (uint8_t)(c - 'a' + 'A');
    }
    return c >= 0x20 && c <= 0x5F ? (uint8_t)c : (uint8_t)'?';
}

C64Result c64_disk_create_blank(const char* name, const char* id, void* out, size_t capacity,
                                C64Error* error) {
    enum { BAM_TRACK = 18, DIRECTORY_SECTOR = 1, BAM_SIZE = 256, DISK_TRACKS = 35 };
    uint8_t* image = out;
    uint8_t* bam;

    if (name == NULL || id == NULL || out == NULL || strlen(id) != 2) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "a name and a two-character ID");
    }
    if (capacity < C64_DISK_BLANK_SIZE) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                             "a blank disk needs %u bytes and the buffer has %zu",
                             C64_DISK_BLANK_SIZE, capacity);
    }
    memset(image, 0, C64_DISK_BLANK_SIZE);
    bam = image + blank_offset(BAM_TRACK, 0);
    bam[0] = BAM_TRACK;
    bam[1] = DIRECTORY_SECTOR;
    bam[2] = 'A'; /* DOS version */
    for (unsigned track = 1; track <= DISK_TRACKS; track++) {
        const unsigned sectors = sectors_in(track);
        uint8_t* entry = bam + 4 * track;
        unsigned free_sectors = sectors;

        entry[1] = 0xFF;
        entry[2] = 0xFF;
        entry[3] = (uint8_t)(sectors == 21   ? 0x1F
                             : sectors == 19 ? 0x07
                             : sectors == 18 ? 0x03
                                             : 0x01);
        if (track == BAM_TRACK) {
            entry[1] = 0xFC; /* the BAM and the first directory block are in use */
            free_sectors -= 2;
        }
        entry[0] = (uint8_t)free_sectors;
    }
    memset(bam + 0x90, 0xA0, 16);
    for (unsigned i = 0; i < 16 && name[i] != '\0'; i++) {
        bam[0x90 + i] = petscii_of(name[i]);
    }
    bam[0xA0] = 0xA0;
    bam[0xA1] = 0xA0;
    bam[0xA2] = petscii_of(id[0]);
    bam[0xA3] = petscii_of(id[1]);
    bam[0xA4] = 0xA0;
    bam[0xA5] = '2';
    bam[0xA6] = 'A';
    memset(bam + 0xA7, 0xA0, 4);
    image[blank_offset(BAM_TRACK, DIRECTORY_SECTOR) + 1] = 0xFF; /* the only directory block */
    return C64_RESULT_OK;
}
