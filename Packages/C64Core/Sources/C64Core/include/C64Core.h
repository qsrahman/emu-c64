#ifndef C64_CORE_PUBLIC_H
#define C64_CORE_PUBLIC_H

/* Public C API of the emulation core. The chips are internal: a C64Machine owns and wires them. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c64_types.h"

/* Bumped on every incompatible change to this header. */
#define C64_CORE_API_VERSION 1u

/* The project's version. CMake reads it from here; scripts/validate-build-configs.sh checks that
 * the app's MARKETING_VERSION matches. */
#define C64_CORE_VERSION "0.1.0"

/* The API version the library was built with. Safe to call from any thread. */
uint32_t c64_core_api_version(void);

/* A static, NUL-terminated string such as "0.1.0". Owned by the library; safe from any thread. */
const char* c64_core_version_string(void);

/* __STDC_VERSION__ of the compiler that built the library, so tests can check that every build
 * path compiled it as C17. */
long c64_core_c_standard(void);

/* ---- machine ----
 *
 * A machine is not thread-safe: give it one owner, which makes every call. Nothing here touches
 * the filesystem; the caller reads firmware and passes the bytes in. */

typedef struct C64Machine C64Machine;

typedef enum C64FirmwareRole {
    C64_FIRMWARE_BASIC,  /* 8 KiB */
    C64_FIRMWARE_KERNAL, /* 8 KiB */
    C64_FIRMWARE_CHARGEN /* 4 KiB */
} C64FirmwareRole;

#define C64_BASIC_SIZE 8192u
#define C64_KERNAL_SIZE 8192u
#define C64_CHARGEN_SIZE 4096u
#define C64_SHA256_SIZE 32u

/* A copy of the machine's status. Holds no pointers. */
typedef struct C64MachineSnapshot {
    bool powered;
    bool jammed;       /* the CPU ran a JAM opcode; only reset recovers */
    uint32_t clock_hz; /* CPU cycles per second for this model */
    C64Cycle cycles;   /* since power on */
    C64Word pc;
    C64Byte a, x, y, sp, p;
    C64Word raster_line;
} C64MachineSnapshot;

/* Creates a powered-off machine with no firmware. On success *out owns it and must be passed to
 * c64_machine_destroy; on failure *out is NULL. */
C64Result c64_machine_create(const C64MachineModel* model, C64Machine** out, C64Error* error);
void c64_machine_destroy(C64Machine* machine); /* NULL is allowed. */

/* Copies length bytes and the fingerprint; neither pointer is retained. length must be exactly
 * the role's size. Fails while powered on. A failed load leaves earlier firmware in place. */
C64Result c64_machine_load_firmware(C64Machine* machine, C64FirmwareRole role, const void* bytes,
                                    size_t length, const uint8_t sha256[C64_SHA256_SIZE],
                                    C64Error* error);

/* Clears memory and starts from reset. Needs all three firmware images. */
C64Result c64_machine_power_on(C64Machine* machine, C64Error* error);
void c64_machine_power_off(C64Machine* machine);
/* The reset button: memory is kept. Does nothing when off. */
void c64_machine_reset(C64Machine* machine);

/* Runs exactly count CPU cycles. Fails if the machine is off. Never allocates. */
C64Result c64_machine_run_cycles(C64Machine* machine, uint64_t count, C64Error* error);

void c64_machine_get_snapshot(const C64Machine* machine, C64MachineSnapshot* out);

#endif
