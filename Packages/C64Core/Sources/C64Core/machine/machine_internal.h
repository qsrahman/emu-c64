#ifndef C64_MACHINE_MACHINE_INTERNAL_H
#define C64_MACHINE_MACHINE_INTERNAL_H

/* What the files of the machine module share: the machine's state, and the parts of it that live
 * in other files. Nothing outside machine/ includes this. */
#include "C64Core.h"
#include "audio/ring.h"
#include "audio/sid.h"
#include "core/bus.h"
#include "hardware/pla.h"
#include "hardware/port6510.h"
#include "io/cia.h"
#include "io/keyboard.h"
#include "m6502.h"
#include "memory/memory.h"
#include "video/frames.h"
#include "video/vicii.h"

#define COLOR_RAM_SIZE 1024u

struct C64Machine {
    C64MachineModel model;
    M6502* cpu;
    C64Port* port;
    C64Ram* ram;
    C64VicII vic;
    C64FrameExchange* frames; /* borrowed; may be NULL */
    C64Sid sid;
    C64Audio* audio;   /* borrowed; may be NULL */
    int debug_exit;    /* the last value written to $D7FF, or -1; test programs report there */
    C64CycleHook hook; /* may be NULL */
    void* hook_context;
    C64CycleTrace trace; /* the CPU's access in the current cycle; used only with a hook */
    C64PlaLines lines;
    bool powered;
    C64Cycle cycles;
    C64Byte color[COLOR_RAM_SIZE];
    C64Cia cia[2];        /* CIA 1 at $DC00, CIA 2 at $DD00 */
    C64Keyboard keyboard; /* the matrix and the joysticks */
    bool restore;         /* the RESTORE key, which is wired to NMI instead */
    /* What the SID's POT registers read for each control port's X and Y, 255 with nothing
     * attached. Like the keys, this belongs to the host and is not part of a save state. */
    uint8_t pot[2][2];
    uint8_t mouse_counter[2][2]; /* a 1351's position counters, of which 6 bits count */
    C64Byte basic[C64_BASIC_SIZE];
    C64Byte kernal[C64_KERNAL_SIZE];
    C64Byte chargen[C64_CHARGEN_SIZE];
    uint8_t fingerprints[3][C64_SHA256_SIZE];
    unsigned loaded; /* bit per C64FirmwareRole */
};

/* memory_map.c: the system bus behind the processor port, and what the VIC-II sees. */
C64Byte machine_peek_system(const C64Machine* m, C64Word address);
C64Byte machine_bus_read(void* context, C64Word address, C64BusSource source);
void machine_bus_write(void* context, C64Word address, C64Byte value, C64BusSource source);
C64Byte machine_vic_read(void* context, C64Word address);
C64Byte machine_vic_color(void* context, C64Word index);
C64Byte machine_vic_cpu_bus(void* context);
/* The PLA sees the port's pins, not the port: call after anything that may change them. */
void machine_update_banking(C64Machine* m);

#endif
