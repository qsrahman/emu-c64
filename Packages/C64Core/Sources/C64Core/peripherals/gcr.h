#ifndef C64_PERIPHERALS_GCR_H
#define C64_PERIPHERALS_GCR_H

#include <stddef.h>
#include <stdint.h>

/* How a 1541 records a track: Group Code Recording, where every 4 bits are written as 5 so that no
 * more than two zero bits follow each other, which leaves a run of ten or more one bits free to
 * mark the start of a block ("sync"). The track here is a ring of bytes as the head reads them,
 * after the sync has told it where a byte starts. A sync is a run of ten or more 1 bits, which here
 * is two or more bytes of $FF; recorded data has at most eight in a row, so it can hold a lone $FF
 * but never two.
 *
 * A sector on the track, in order: sync (5 x $FF), the 8-byte header block as 10 GCR bytes, a gap
 * (9 x $55), sync again, the 260-byte data block as 325 GCR bytes, and a tail gap ($55). The
 * header block is $08, its checksum, sector, track, ID2, ID1, $0F, $0F; the data block is $07, 256
 * bytes, their checksum (the XOR), $00, $00. The sectors are numbered in order around the track:
 * the interleave of a file's blocks is in how the disk's blocks are chained, not in the layout. */

#define C64_GCR_MAX_TRACKS 40u
#define C64_GCR_MAX_TRACK_BYTES 7692u

/* Tracks are numbered from 1. */
unsigned c64_gcr_sectors(unsigned track); /* 21, 19, 18 or 17 */
unsigned c64_gcr_zone(unsigned track);    /* the density code the drive sets: 3 down to 0 */
unsigned c64_gcr_track_bytes(
    unsigned track); /* bytes of GCR in one turn: 200 ms at 26 to 32 cycles a byte */
unsigned c64_gcr_cycles_per_byte(unsigned zone);

/* Writes the whole track to out, which holds C64_GCR_MAX_TRACK_BYTES, from sectors (the sectors'
 * 256 bytes each, in order). Returns the length, which is c64_gcr_track_bytes. */
size_t c64_gcr_encode_track(unsigned track, const uint8_t* sectors, uint8_t id1, uint8_t id2,
                            uint8_t* out);

/* Finds the sectors on a track and copies the data of each whose header and data checksums are
 * right into sectors_out, 256 bytes at its number's place. Returns a bit for each one found. A
 * sector that is damaged or not there leaves its place alone. */
uint32_t c64_gcr_decode_track(unsigned track, const uint8_t* gcr, size_t length,
                              uint8_t* sectors_out);

#endif
