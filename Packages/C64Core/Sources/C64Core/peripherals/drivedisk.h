#ifndef C64_PERIPHERALS_DRIVEDISK_H
#define C64_PERIPHERALS_DRIVEDISK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "C64Core.h"
#include "core/state_io.h"
#include "peripherals/gcr.h"

/* A disk in the drive: its sectors as the D64 had them, and every track as the GCR the head
 * reads. The drive reads and writes the tracks; the sector image is what the disk was when it was
 * put in or last saved, and the tracks the head has written since are decoded back onto it when
 * the disk is exported. Tracks are laid out in the one regular way, with the disk ID from the BAM.
 * A D64 error table is read past and ignored: every sector reads as good. */

#define C64_DRIVE_DISK_SECTORS 802u /* 42 tracks; a 35-track disk uses the first 683 */

typedef struct C64DriveDisk {
    unsigned tracks; /* 35 or 40 */
    bool write_protected;
    bool modified; /* a track was written since the disk went in or was last saved */
    uint8_t id1, id2;
    uint8_t image[C64_DRIVE_DISK_SECTORS * 256u];
    uint8_t gcr[C64_GCR_MAX_TRACKS][C64_GCR_MAX_TRACK_BYTES];
    uint16_t length[C64_GCR_MAX_TRACKS]; /* bytes recorded on the track */
    bool dirty[C64_GCR_MAX_TRACKS]; /* written to since the image was last brought up to date */
} C64DriveDisk;

/* The sector's place in the image, in bytes, or -1 if the disk has no such one. */
long c64_drive_disk_offset(unsigned tracks, unsigned track, unsigned sector);

/* Builds a disk from a D64 (35, or 40 to 42 tracks, with or without the error codes). The caller owns it and frees
 * it with free(). NULL with *error set if the image is not one. */
C64DriveDisk* c64_drive_disk_create(const void* bytes, size_t length, bool write_protected,
                                    C64Error* error);

/* The image as it is now, the written tracks decoded onto it: the sectors of all its tracks into out,
 * which must hold that (C64_DRIVE_DISK_SECTORS * 256 is always enough). Returns the length. */
size_t c64_drive_disk_export(const C64DriveDisk* disk, uint8_t* out);

/* Makes the image what export gives, and the tracks no longer dirty. The disk ID is read from the
 * BAM again, since a format changes it. */
void c64_drive_disk_commit(C64DriveDisk* disk);

/* A save state keeps the image the disk was put in with, and the raw GCR of the tracks the drive has
 * written since, which cannot be told apart from an image without losing what was written. Loading
 * returns a new disk, or NULL if the data is not one (with the reader's position unspecified). */
void c64_drive_disk_save_state(const C64DriveDisk* disk, C64StateWriter* writer);
C64DriveDisk* c64_drive_disk_load_state(C64StateReader* reader);

/* Lays track out again from the image; track is 1-based. */
void c64_drive_disk_rebuild_track(C64DriveDisk* disk, unsigned track);

#endif
