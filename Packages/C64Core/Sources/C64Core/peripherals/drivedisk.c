#include "peripherals/drivedisk.h"

#include <stdlib.h>
#include <string.h>

#include "core/error.h"

#define SECTOR_SIZE 256u
#define BAM_TRACK 18u
#define ID_OFFSET 0xA2u

/* The surface goes on past the image's last track: blank, writable, and kept only in memory,
 * neither saved to the image nor in a save state. */
static void blank_past_the_image(C64DriveDisk* disk) {
    for (unsigned track = disk->tracks + 1; track <= C64_GCR_MAX_TRACKS; track++) {
        disk->length[track - 1] = (uint16_t)c64_gcr_track_bytes(track);
    }
}

/* Tracks past the 35th have 17 sectors each. */
static size_t image_sectors(unsigned tracks) {
    return 683u + 17u * (tracks - 35u);
}

long c64_drive_disk_offset(unsigned tracks, unsigned track, unsigned sector) {
    unsigned block = 0;

    if (track < 1 || track > tracks || sector >= c64_gcr_sectors(track)) {
        return -1;
    }
    for (unsigned t = 1; t < track; t++) {
        block += c64_gcr_sectors(t);
    }
    return (long)(block + sector) * (long)SECTOR_SIZE;
}

void c64_drive_disk_rebuild_track(C64DriveDisk* disk, unsigned track) {
    const long offset = c64_drive_disk_offset(disk->tracks, track, 0);

    if (offset >= 0) {
        disk->length[track - 1] = (uint16_t)c64_gcr_encode_track(
            track, disk->image + offset, disk->id1, disk->id2, disk->gcr[track - 1]);
        disk->dirty[track - 1] = false;
    }
}

C64DriveDisk* c64_drive_disk_create(const void* bytes, size_t length, bool write_protected,
                                    C64Error* error) {
    C64DriveDisk* disk;
    unsigned tracks;
    long bam;

    if (bytes == NULL) {
        (void)c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no disk image");
        return NULL;
    }
    tracks = 0;
    for (unsigned count = 35; count <= C64_GCR_MAX_TRACKS && tracks == 0; count++) {
        const size_t sectors = image_sectors(count);

        if ((count == 35 || count >= 40) &&
            (length == sectors * SECTOR_SIZE || length == sectors * (SECTOR_SIZE + 1u))) {
            tracks = count;
        }
    }
    if (tracks == 0) {
        (void)c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                            "a D64 is 174848 bytes, or 196608 to 205312 with 40 to 42 tracks, "
                            "not %zu",
                            length);
        return NULL;
    }
    disk = calloc(1, sizeof *disk);
    if (disk == NULL) {
        (void)c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate the disk");
        return NULL;
    }
    disk->tracks = tracks;
    disk->write_protected = write_protected;
    memcpy(disk->image, bytes, image_sectors(tracks) * SECTOR_SIZE);
    bam = c64_drive_disk_offset(tracks, BAM_TRACK, 0);
    disk->id1 = disk->image[bam + ID_OFFSET];
    disk->id2 = disk->image[bam + ID_OFFSET + 1];
    for (unsigned track = 1; track <= tracks; track++) {
        c64_drive_disk_rebuild_track(disk, track);
    }
    blank_past_the_image(disk);
    return disk;
}

size_t c64_drive_disk_export(const C64DriveDisk* disk, uint8_t* out) {
    const size_t size = image_sectors(disk->tracks) * SECTOR_SIZE;

    if (out != disk->image) {
        memcpy(out, disk->image, size);
    }
    for (unsigned track = 1; track <= disk->tracks; track++) {
        if (disk->dirty[track - 1]) {
            const long offset = c64_drive_disk_offset(disk->tracks, track, 0);

            (void)c64_gcr_decode_track(track, disk->gcr[track - 1], disk->length[track - 1],
                                       out + offset);
        }
    }
    return size;
}

void c64_drive_disk_commit(C64DriveDisk* disk) {
    const long bam = c64_drive_disk_offset(disk->tracks, BAM_TRACK, 0);

    (void)c64_drive_disk_export(disk, disk->image);
    memset(disk->dirty, 0, sizeof disk->dirty);
    disk->modified = false;
    disk->id1 = disk->image[bam + ID_OFFSET]; /* a format may have given the disk a new one */
    disk->id2 = disk->image[bam + ID_OFFSET + 1];
}

void c64_drive_disk_save_state(const C64DriveDisk* disk, C64StateWriter* writer) {
    c64_state_put_u8(writer, (uint8_t)disk->tracks);
    c64_state_put_bool(writer, disk->write_protected);
    c64_state_put_bool(writer, disk->modified);
    c64_state_put_u8(writer, disk->id1);
    c64_state_put_u8(writer, disk->id2);
    c64_state_put_bytes(writer, disk->image, image_sectors(disk->tracks) * SECTOR_SIZE);
    for (unsigned track = 1; track <= disk->tracks; track++) {
        c64_state_put_bool(writer, disk->dirty[track - 1]);
        if (disk->dirty[track - 1]) {
            c64_state_put_u16(writer, disk->length[track - 1]);
            c64_state_put_bytes(writer, disk->gcr[track - 1], disk->length[track - 1]);
        }
    }
}

C64DriveDisk* c64_drive_disk_load_state(C64StateReader* reader) {
    C64DriveDisk* disk;
    const unsigned tracks = c64_state_get_u8(reader);
    const bool write_protected = c64_state_get_bool(reader);
    const bool modified = c64_state_get_bool(reader);
    const uint8_t id1 = c64_state_get_u8(reader);
    const uint8_t id2 = c64_state_get_u8(reader);

    if (reader->error || (tracks != 35 && (tracks < 40 || tracks > C64_GCR_MAX_TRACKS))) {
        return NULL;
    }
    disk = calloc(1, sizeof *disk);
    if (disk == NULL) {
        return NULL;
    }
    disk->tracks = tracks;
    disk->write_protected = write_protected;
    disk->modified = modified;
    disk->id1 = id1;
    disk->id2 = id2;
    c64_state_get_bytes(reader, disk->image, image_sectors(tracks) * SECTOR_SIZE);
    blank_past_the_image(disk);
    for (unsigned track = 1; track <= tracks; track++) {
        c64_drive_disk_rebuild_track(disk, track);
        if (c64_state_get_bool(reader)) {
            const unsigned length = c64_state_get_u16(reader);

            if (length != c64_gcr_track_bytes(track)) {
                reader->error = true;
                break;
            }
            c64_state_get_bytes(reader, disk->gcr[track - 1], length);
            disk->dirty[track - 1] = true;
        }
    }
    if (reader->error) {
        free(disk);
        return NULL;
    }
    return disk;
}
