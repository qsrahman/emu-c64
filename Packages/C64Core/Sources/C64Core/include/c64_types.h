#ifndef C64_TYPES_H
#define C64_TYPES_H

/* Value types shared by the public API and the core. */

#include <stdint.h>

typedef uint8_t C64Byte;
typedef uint16_t C64Word;
typedef uint64_t C64Cycle; /* monotonically increasing; never wraps in practice */

typedef enum C64Result {
    C64_RESULT_OK = 0,
    C64_RESULT_INVALID_ARGUMENT,
    C64_RESULT_OUT_OF_MEMORY,
    C64_RESULT_IO_ERROR,
    C64_RESULT_UNSUPPORTED_FORMAT,
    C64_RESULT_MISSING_FIRMWARE,
    C64_RESULT_INVALID_STATE, /* e.g. running a machine that is off */
    C64_RESULT_CORRUPT_DATA,  /* damaged, truncated or impossible contents */
    C64_RESULT_INCOMPATIBLE   /* intact, but for another machine model or firmware */
} C64Result;

/* Caller-owned storage for the detail of a failure. */
typedef struct C64Error {
    C64Result code;
    char message[256];
} C64Error;

typedef enum C64VideoStandard { C64_VIDEO_PAL, C64_VIDEO_NTSC } C64VideoStandard;
typedef enum C64SidModel { C64_SID_6581, C64_SID_8580 } C64SidModel;

/* Which machine to emulate. */
typedef struct C64MachineModel {
    C64VideoStandard video_standard;
    C64SidModel sid_model;
} C64MachineModel;

#endif
