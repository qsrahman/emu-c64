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
#include "peripherals/drive1541.h"
#include "peripherals/iec.h"
#include "video/frames.h"
#include "video/vicii.h"

#define COLOR_RAM_SIZE 1024u
#define BUS_MAP_LINES 312u

struct C64Machine {
    C64MachineModel model;
    m6502_t cpu;
    m6502_cycle_info_t cpu_cycle; /* what the last tick did on the bus */
    bool cpu_boundary;            /* the next cycle starts an instruction (also while RDY holds it) */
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
    uint64_t frames_finished;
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
    unsigned loaded; /* bit per C64FirmwareRole, of the computer's three */

    /* The serial bus and the drive on it, if one is attached. The drive's clock is 1 MHz, so it
     * runs its cycles in step with the master clock: drive_phase counts toward the next one. */
    C64IecBus iec;
    C64Drive1541 drive;
    bool drive_attached;
    bool drive_rom_loaded;
    uint8_t drive_fingerprint[C64_SHA256_SIZE];
    uint32_t drive_phase;
    uint8_t computer_lines_before; /* what the computer pulled a cycle ago */

    /* The debugger's, none of it part of a save state. */
    C64Word instruction_address; /* the PC at the last instruction boundary */
    uint8_t breakpoints[0x10000 / 8];
    unsigned breakpoint_count;
    struct {
        C64Word address;
        C64Condition condition;
    } conditions[C64_MAX_CONDITIONS];
    unsigned condition_count;
    unsigned break_interrupts; /* C64_BREAK_* */
    int break_line;            /* or -1 */
    C64Stop event_pending;     /* an interrupt or the raster line, waiting for a boundary */
    bool stepping_out;
    C64Byte out_sp;      /* the stack pointer when the step out began */
    C64Byte last_sp;     /* and at the last boundary, */
    C64Byte last_opcode; /* with what was about to run there */
    uint8_t watch_read[0x10000 / 8];
    uint8_t watch_write[0x10000 / 8];
    unsigned watch_count; /* addresses with either */
    bool watch_pending;   /* hit, and the instruction is not over yet */
    C64WatchHit watch_hit;
    bool stepping_over;
    C64Word step_address; /* where a step over ends, */
    C64Byte step_sp;      /* with the stack at least this far unwound */
    unsigned capture;     /* C64_CAPTURE_* */
    C64CycleTrace history[C64_TRACE_CAPACITY];
    size_t history_next, history_count;
    uint8_t bus_map[BUS_MAP_LINES][C64_VIC_MAX_CYCLES]; /* what each cycle of a line last did */
};

/* machine.c: one master cycle, numbered cycle. The caller counts it in cycles. */
void machine_run_cycle(C64Machine* m, C64Cycle cycle);
/* debug.c: notes a cycle that just ran for the trace and the overlay, and tints a finished frame. */
void machine_capture(C64Machine* m);
void machine_apply_overlay(C64Machine* m);

/* memory_map.c: the system bus behind the processor port, and what the VIC-II sees. */
C64Byte machine_peek_system(const C64Machine* m, C64Word address);
C64Byte machine_bus_read(void* context, C64Word address, C64BusSource source);
void machine_bus_write(void* context, C64Word address, C64Byte value, C64BusSource source);
C64Byte machine_vic_read(void* context, C64Word address);
C64Byte machine_vic_color(void* context, C64Word index);
C64Byte machine_vic_cpu_bus(void* context);
/* The PLA sees the port's pins, not the port: call after anything that may change them. */
void machine_update_banking(C64Machine* m);
/* The computer's pull on the serial bus follows CIA 2's port A: call after anything that may
 * change it. */
void machine_sync_iec(C64Machine* m);
/* The levels on a CIA's port pins; chip is 0 or 1. */
void machine_port_pins(const C64Machine* m, unsigned chip, C64Byte* a, C64Byte* b);
/* Passes CIA 1's port B bit 4 on to the VIC-II; call after anything that can move it. */
void machine_update_light_pen(C64Machine* m);

#endif
