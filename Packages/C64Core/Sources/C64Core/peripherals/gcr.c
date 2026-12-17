#include "peripherals/gcr.h"

#include <stdbool.h>
#include <string.h>

#define SECTOR_SIZE 256u
#define SYNC_BYTES 5u
#define HEADER_GCR 10u
#define HEADER_GAP 9u
#define DATA_BLOCK 260u
#define DATA_GCR 325u
#define GAP_BYTE 0x55u
#define HEADER_MARK 0x08u
#define DATA_MARK 0x07u
#define SECTOR_BYTES (SYNC_BYTES + HEADER_GCR + HEADER_GAP + SYNC_BYTES + DATA_GCR)

static const uint8_t gcr_code[16] = { 0x0A, 0x0B, 0x12, 0x13, 0x0E, 0x0F, 0x16, 0x17,
                                      0x09, 0x19, 0x1A, 0x1B, 0x0D, 0x1D, 0x1E, 0x15 };

unsigned c64_gcr_sectors(unsigned track) {
    return track <= 17 ? 21 : track <= 24 ? 19 : track <= 30 ? 18 : 17;
}

unsigned c64_gcr_zone(unsigned track) {
    return track <= 17 ? 3 : track <= 24 ? 2 : track <= 30 ? 1 : 0;
}

unsigned c64_gcr_cycles_per_byte(unsigned zone) {
    return 32u - 2u * (zone & 3u);
}

/* One turn is 200 ms at 1 MHz (300 rpm): 200000 cycles over the cycles a byte takes. */
unsigned c64_gcr_track_bytes(unsigned track) {
    return 200000u / c64_gcr_cycles_per_byte(c64_gcr_zone(track));
}

/* Four bytes make 40 bits: five GCR bytes. */
static void encode_group(const uint8_t in[4], uint8_t out[5]) {
    uint64_t bits = 0;

    for (unsigned i = 0; i < 4; i++) {
        bits = (bits << 10) | ((uint64_t)gcr_code[in[i] >> 4] << 5) | gcr_code[in[i] & 15u];
    }
    for (unsigned i = 0; i < 5; i++) {
        out[i] = (uint8_t)(bits >> (8u * (4u - i)));
    }
}

/* The inverse, or false if any 5 bits are not a code. */
static bool decode_group(const uint8_t in[5], uint8_t out[4]) {
    static int8_t nibble[32];
    static bool ready;
    uint64_t bits = 0;

    if (!ready) {
        memset(nibble, -1, sizeof nibble);
        for (unsigned i = 0; i < 16; i++) {
            nibble[gcr_code[i]] = (int8_t)i;
        }
        ready = true;
    }
    for (unsigned i = 0; i < 5; i++) {
        bits = (bits << 8) | in[i];
    }
    for (unsigned i = 0; i < 4; i++) {
        const int high = nibble[(bits >> (35u - 10u * i)) & 31u];
        const int low = nibble[(bits >> (30u - 10u * i)) & 31u];

        if (high < 0 || low < 0) {
            return false;
        }
        out[i] = (uint8_t)((high << 4) | low);
    }
    return true;
}

static uint8_t* put_sync(uint8_t* at) {
    memset(at, 0xFF, SYNC_BYTES);
    return at + SYNC_BYTES;
}

size_t c64_gcr_encode_track(unsigned track, const uint8_t* sectors, uint8_t id1, uint8_t id2,
                            uint8_t* out) {
    const unsigned count = c64_gcr_sectors(track);
    const unsigned length = c64_gcr_track_bytes(track);
    const unsigned gap = (length - count * SECTOR_BYTES) / count;
    const unsigned extra = length - count * (SECTOR_BYTES + gap);
    uint8_t* at = out;

    for (unsigned sector = 0; sector < count; sector++) {
        const uint8_t* data = sectors + (size_t)sector * SECTOR_SIZE;
        uint8_t header[8] = {
            HEADER_MARK, 0, (uint8_t)sector, (uint8_t)track, id2, id1, 0x0F, 0x0F
        };
        uint8_t block[DATA_BLOCK];
        uint8_t checksum = 0;

        header[1] = (uint8_t)(header[2] ^ header[3] ^ header[4] ^ header[5]);
        at = put_sync(at);
        encode_group(header, at);
        encode_group(header + 4, at + 5);
        at += HEADER_GCR;
        memset(at, GAP_BYTE, HEADER_GAP);
        at += HEADER_GAP;
        at = put_sync(at);

        block[0] = DATA_MARK;
        memcpy(block + 1, data, SECTOR_SIZE);
        for (unsigned i = 0; i < SECTOR_SIZE; i++) {
            checksum ^= data[i];
        }
        block[257] = checksum;
        block[258] = 0;
        block[259] = 0;
        for (unsigned i = 0; i < DATA_BLOCK / 4; i++) {
            encode_group(block + 4 * i, at + 5 * i);
        }
        at += DATA_GCR;
        memset(at, GAP_BYTE, gap + (sector + 1 == count ? extra : 0));
        at += gap + (sector + 1 == count ? extra : 0);
    }
    return (size_t)(at - out);
}

/* ---- reading a track back ---- */

static uint8_t byte_at(const uint8_t* gcr, size_t length, size_t index) {
    return gcr[index % length];
}

/* Decodes groups from the ring starting at index into out; false if a code is not valid. */
static bool decode_block(const uint8_t* gcr, size_t length, size_t index, unsigned groups,
                         uint8_t* out) {
    uint8_t five[5];

    for (unsigned g = 0; g < groups; g++) {
        for (unsigned i = 0; i < 5; i++) {
            five[i] = byte_at(gcr, length, index + 5 * g + i);
        }
        if (!decode_group(five, out + 4 * g)) {
            return false;
        }
    }
    return true;
}

uint32_t c64_gcr_decode_track(unsigned track, const uint8_t* gcr, size_t length,
                              uint8_t* sectors_out) {
    const unsigned count = c64_gcr_sectors(track);
    uint32_t found = 0;
    size_t i = 0;

    if (length < SECTOR_BYTES) {
        return 0;
    }
    while (i < length) {
        size_t j;
        uint8_t header[8];

        /* A sync is a run of $FF; start only at the beginning of one, as the ring is a circle. */
        if (byte_at(gcr, length, i) != 0xFF || byte_at(gcr, length, i + 1) != 0xFF ||
            byte_at(gcr, length, i + length - 1) == 0xFF) {
            i++;
            continue;
        }
        j = i;
        while (j < i + length && byte_at(gcr, length, j) == 0xFF) {
            j++;
        }
        i = j;
        if (!decode_block(gcr, length, j, 2, header) || header[0] != HEADER_MARK ||
            header[1] != (uint8_t)(header[2] ^ header[3] ^ header[4] ^ header[5]) ||
            header[3] != track || header[2] >= count) {
            continue;
        }
        /* The data block follows after the gap and a sync of its own. */
        size_t k = j + HEADER_GCR;
        const size_t search_end = k + 4 * HEADER_GAP;
        while (k < search_end && byte_at(gcr, length, k) != 0xFF) {
            k++;
        }
        if (k == search_end) {
            continue;
        }
        while (byte_at(gcr, length, k) == 0xFF && k < search_end + 4 * SYNC_BYTES) {
            k++;
        }
        uint8_t block[DATA_BLOCK];
        if (!decode_block(gcr, length, k, DATA_BLOCK / 4, block) || block[0] != DATA_MARK) {
            continue;
        }
        uint8_t checksum = 0;
        for (unsigned n = 0; n < SECTOR_SIZE; n++) {
            checksum ^= block[1 + n];
        }
        if (checksum != block[257]) {
            continue;
        }
        memcpy(sectors_out + (size_t)header[2] * SECTOR_SIZE, block + 1, SECTOR_SIZE);
        found |= 1u << header[2];
        i = k + DATA_GCR;
    }
    return found;
}
