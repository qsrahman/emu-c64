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
#define C64_CORE_VERSION "0.7.19"

/* The API version the library was built with. Safe to call from any thread. */
uint32_t c64_core_api_version(void);

/* A static, NUL-terminated string such as "0.1.0". Owned by the library; safe from any thread. */
const char* c64_core_version_string(void);

/* __STDC_VERSION__ of the compiler that built the library, so tests can check that every build
 * path compiled it as C17. */
long c64_core_c_standard(void);

/* ---- video frames ----
 *
 * Completed frames pass from the machine to a renderer through a C64FrameExchange: three
 * preallocated buffers, one producer (the machine's owner) and one consumer (the renderer), which
 * may be on different threads. Neither ever waits for the other. It is separate from the machine
 * so that it can outlive it. */

/* BGRA, 8 bits per channel, alpha 255. */
#define C64_FRAME_MAX_WIDTH 416u
#define C64_FRAME_MAX_HEIGHT 286u
#define C64_FRAME_MAX_BYTES (C64_FRAME_MAX_WIDTH * C64_FRAME_MAX_HEIGHT * 4u)

typedef struct C64Rect {
    uint32_t x, y, width, height;
} C64Rect;

typedef struct C64VideoFrame {
    const uint8_t* pixels; /* valid until the lease is released */
    uint32_t width, height, stride;
    uint64_t sequence; /* counts frames published; a repeat means nothing new */
    C64Rect display;   /* the 320x200 text window */
    C64Rect bordered;  /* what a typical monitor shows */
} C64VideoFrame;

typedef struct C64FrameExchange C64FrameExchange;

C64Result c64_frames_create(C64FrameExchange** out, C64Error* error);
/* Neither side may be using it. NULL is allowed. */
void c64_frames_destroy(C64FrameExchange* frames);
/* Leases the newest completed frame. False if none has been published or a lease is already
 * held. Consumer only. */
bool c64_frames_acquire(C64FrameExchange* frames, C64VideoFrame* out);
/* Ends the lease. Consumer only. */
void c64_frames_release(C64FrameExchange* frames);

typedef enum C64Palette { C64_PALETTE_PEPTO, C64_PALETTE_COLODORE, C64_PALETTE_COUNT } C64Palette;

/* The keyboard. The first 64 are positions in the 8x8 matrix, in order: the key at CIA 1 port A
 * line a and port B line b is 8a + b. RESTORE is not in the matrix: it raises an NMI. */
typedef enum C64Key {
    C64_KEY_DEL,
    C64_KEY_RETURN,
    C64_KEY_CURSOR_RIGHT,
    C64_KEY_F7,
    C64_KEY_F1,
    C64_KEY_F3,
    C64_KEY_F5,
    C64_KEY_CURSOR_DOWN,
    C64_KEY_3,
    C64_KEY_W,
    C64_KEY_A,
    C64_KEY_4,
    C64_KEY_Z,
    C64_KEY_S,
    C64_KEY_E,
    C64_KEY_LEFT_SHIFT,
    C64_KEY_5,
    C64_KEY_R,
    C64_KEY_D,
    C64_KEY_6,
    C64_KEY_C,
    C64_KEY_F,
    C64_KEY_T,
    C64_KEY_X,
    C64_KEY_7,
    C64_KEY_Y,
    C64_KEY_G,
    C64_KEY_8,
    C64_KEY_B,
    C64_KEY_H,
    C64_KEY_U,
    C64_KEY_V,
    C64_KEY_9,
    C64_KEY_I,
    C64_KEY_J,
    C64_KEY_0,
    C64_KEY_M,
    C64_KEY_K,
    C64_KEY_O,
    C64_KEY_N,
    C64_KEY_PLUS,
    C64_KEY_P,
    C64_KEY_L,
    C64_KEY_MINUS,
    C64_KEY_PERIOD,
    C64_KEY_COLON,
    C64_KEY_AT,
    C64_KEY_COMMA,
    C64_KEY_POUND,
    C64_KEY_ASTERISK,
    C64_KEY_SEMICOLON,
    C64_KEY_HOME,
    C64_KEY_RIGHT_SHIFT,
    C64_KEY_EQUALS,
    C64_KEY_UP_ARROW,
    C64_KEY_SLASH,
    C64_KEY_1,
    C64_KEY_LEFT_ARROW,
    C64_KEY_CONTROL,
    C64_KEY_2,
    C64_KEY_SPACE,
    C64_KEY_COMMODORE,
    C64_KEY_Q,
    C64_KEY_RUN_STOP,
    C64_KEY_RESTORE,
    C64_KEY_COUNT
} C64Key;

/* Joystick switches, as bits that are set while pressed. */
#define C64_JOY_UP 0x01u
#define C64_JOY_DOWN 0x02u
#define C64_JOY_LEFT 0x04u
#define C64_JOY_RIGHT 0x08u
#define C64_JOY_FIRE 0x10u

/* ---- audio samples ----
 *
 * The SID's output passes to the host through a C64Audio: a preallocated ring of signed 16-bit
 * mono samples with one producer (the machine's owner) and one consumer (the audio callback).
 * Neither blocks or allocates. Like the frame exchange it can outlive the machine. */

typedef struct C64Audio C64Audio;

typedef struct C64AudioStats {
    uint64_t underruns; /* reads that had to be padded with silence */
    uint64_t overruns;  /* samples dropped because the ring was full */
} C64AudioStats;

/* capacity is in samples and must be a power of two. */
C64Result c64_audio_create(size_t capacity, C64Audio** out, C64Error* error);
void c64_audio_destroy(C64Audio* audio); /* neither side may be using it; NULL is allowed */
/* Consumer. Fills all count samples, with silence where there are none, and returns how many were
 * real. Safe on a real-time thread. */
size_t c64_audio_read(C64Audio* audio, int16_t* destination, size_t count);
/* Producer: everything written so far is skipped by the next read. */
void c64_audio_flush(C64Audio* audio);
/* Producer: a cushion, so playback does not start on the edge of running dry. */
void c64_audio_write_silence(C64Audio* audio, size_t count);
/* Samples waiting to be read. Either side. */
size_t c64_audio_available(const C64Audio* audio);
C64AudioStats c64_audio_stats(const C64Audio* audio);

/* ---- machine ----
 *
 * A machine is not thread-safe: give it one owner, which makes every call. Nothing here touches
 * the filesystem; the caller reads firmware and passes the bytes in. */

typedef struct C64Machine C64Machine;

typedef enum C64FirmwareRole {
    C64_FIRMWARE_BASIC,    /* 8 KiB */
    C64_FIRMWARE_KERNAL,   /* 8 KiB */
    C64_FIRMWARE_CHARGEN,  /* 4 KiB */
    C64_FIRMWARE_DRIVE1541 /* 16 KiB; optional, needed only with a drive attached */
} C64FirmwareRole;

#define C64_BASIC_SIZE 8192u
#define C64_KERNAL_SIZE 8192u
#define C64_CHARGEN_SIZE 4096u
#define C64_DRIVE1541_ROM_SIZE 16384u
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

/* ---- cycle trace ----
 *
 * An optional observer of every master cycle, for debuggers and regression traces. */

typedef enum C64BusAccess {
    C64_BUS_NONE, /* the CPU was held by BA, or worked on its own registers */
    C64_BUS_READ,
    C64_BUS_WRITE
} C64BusAccess;

/* One master cycle as it ran. */
typedef struct C64CycleTrace {
    C64Cycle cycle; /* since power on; the first is 0 */
    C64Word raster_line;
    C64Byte raster_cycle; /* 1 to 63 (PAL) or 65 (NTSC) */
    C64Byte cpu_cycle;    /* cycles of the current instruction run so far; 0 between two */
    C64Word pc;
    /* The CPU's access to the system bus. The processor port at $0000 and $0001 is inside the CPU
     * and does not show. */
    C64BusAccess access;
    C64Word address;
    C64Byte value;
    bool ba; /* the VIC-II holds BA low */
    bool irq, nmi;
} C64CycleTrace;

/* Called on the owner's thread after each cycle. It must not block or call back into the machine.
 * trace is valid only during the call. */
typedef void (*C64CycleHook)(void* context, const C64CycleTrace* trace);

/* Creates a powered-off machine with no firmware. On success *out owns it and must be passed to
 * c64_machine_destroy; on failure *out is NULL. */
C64Result c64_machine_create(const C64MachineModel* model, C64Machine** out, C64Error* error);
void c64_machine_destroy(C64Machine* machine); /* NULL is allowed. */

/* Copies length bytes and the fingerprint; neither pointer is retained. length must be exactly
 * the role's size. Fails while powered on. A failed load leaves earlier firmware in place. */
C64Result c64_machine_load_firmware(C64Machine* machine, C64FirmwareRole role, const void* bytes,
                                    size_t length, const uint8_t sha256[C64_SHA256_SIZE],
                                    C64Error* error);

/* Connects or disconnects a 1541 as device 8 on the serial bus. Only while powered off, and
 * connecting needs the drive ROM loaded: C64_RESULT_MISSING_FIRMWARE otherwise. A powered-on
 * machine with a drive starts the drive's CPU along with its own. With no drive the bus is just
 * the computer's. The drive has a CPU, RAM, ROM and two VIAs and talks over the serial lines; its
 * own DOS runs on them and reads and writes the disk through a model of the motor, the head and
 * the GCR on each track. It is accurate to the byte, not the bit: standard DOS operations work,
 * and a fast loader or copy protection that depends on exact timing or on odd data does not.
 *
 * A save state includes the drive and its disk, and loading one attaches or detaches the drive as
 * the state had it. */
C64Result c64_machine_set_drive_attached(C64Machine* machine, bool attached, C64Error* error);

/* What the drive is doing, for the interface and for tests. Everything is zero without a drive. */
typedef struct C64DriveStatus {
    bool attached;
    bool led;             /* the activity LED */
    bool motor;           /* the spindle motor */
    C64Word pc;           /* where the drive's CPU is */
    uint64_t cycles;      /* drive CPU cycles since power on */
    bool disk;            /* a disk is in */
    bool write_protected; /* and cannot be written */
    bool modified;        /* and has been written since it went in or was last committed */
    unsigned track;       /* the track under the head, from 1, or 0 between tracks */
} C64DriveStatus;
void c64_machine_get_drive_status(const C64Machine* machine, C64DriveStatus* out);

/* The disk in the drive. All of these need a drive attached (C64_RESULT_INVALID_STATE otherwise)
 * but work with the machine on or off, and a disk can be changed while a program runs, as a person
 * would: DOS notices the change the way it does on real hardware, though it may take a moment, and
 * a program that has the old disk's BAM in mind gets what it deserves.
 *
 * Insert copies a D64 of 35, or 40 to 42 tracks (174848 to 205312 bytes), with its error table if
 * it has one; the errors are ignored. It replaces any disk that was in; eject takes it out. */
C64Result c64_machine_insert_disk(C64Machine* machine, const void* bytes, size_t length,
                                  bool write_protected, C64Error* error);
void c64_machine_eject_disk(C64Machine* machine);
void c64_machine_set_disk_write_protected(C64Machine* machine, bool write_protected);
/* The disk as it is now, with what the drive has written to it: the size of the image, or 0 with
 * no disk; then the bytes, into a buffer of at least that size. Nothing is changed. */
size_t c64_machine_disk_image_size(const C64Machine* machine);
C64Result c64_machine_read_disk_image(const C64Machine* machine, void* out, size_t capacity,
                                      size_t* written, C64Error* error);
/* Says the host has saved the image: the disk counts as unmodified until it is written to again. */
void c64_machine_commit_disk(C64Machine* machine);

/* Clears memory and starts from reset. Needs all three firmware images. */
C64Result c64_machine_power_on(C64Machine* machine, C64Error* error);
void c64_machine_power_off(C64Machine* machine);
/* The reset button: memory is kept. Does nothing when off. */
void c64_machine_reset(C64Machine* machine);

/* Input. Keys and switches stay down until released; a reset keeps them, power on releases them.
 * Unknown keys and ports are ignored. */
void c64_machine_set_key(C64Machine* machine, C64Key key, bool pressed);
/* port is 1 or 2; switches is a combination of C64_JOY_*. */
void c64_machine_set_joystick(C64Machine* machine, unsigned port, unsigned switches);
/* Paddles and the 1351 mouse. The SID reads one control port's two POT lines at a time, chosen by
 * CIA 1's port A bits 7 and 6 (01 for port 1, 10 for port 2); with nothing attached, or neither
 * selected, they read 255. The settling time of the real lines is not modeled: the value is there
 * at once.
 *
 * Paddles: x and y are the values the SID reads, 0 to 255. A paddle's fire button is a joystick
 * line: C64_JOY_LEFT for the first paddle of a port and C64_JOY_RIGHT for the second (set with
 * c64_machine_set_joystick). Replaces anything set before, including a mouse. */
void c64_machine_set_paddles(C64Machine* machine, unsigned port, uint8_t x, uint8_t y);
/* A 1351 mouse in proportional mode moved by dx to the right and dy down, in counts. The mouse
 * sends its position modulo 64, as software reads it. Its left button is C64_JOY_FIRE and its right
 * button is C64_JOY_UP, set with c64_machine_set_joystick. */
void c64_machine_move_mouse(C64Machine* machine, unsigned port, int dx, int dy);
/* Puts PETSCII text into the KERNAL's keyboard buffer, as if typed, when the buffer is empty.
 * Returns how many bytes it took, which may be 0: offer the rest again later. Only software that
 * reads the keyboard through the KERNAL sees it. */
size_t c64_machine_type_text(C64Machine* machine, const uint8_t* petscii, size_t length);

/* True once BASIC has started and waits at its prompt, which is when a program can be loaded.
 * It reads the KERNAL's message flag, so it needs the KERNAL and BASIC ROMs or work-alikes. */
bool c64_machine_basic_ready(const C64Machine* machine);

/* ---- programs ----
 *
 * A PRG is a two-byte little-endian load address followed by the bytes that belong there. */

typedef struct C64Program {
    C64Word address; /* where the first byte goes */
    uint32_t length; /* bytes, not counting the address */
    bool basic;      /* loads at $0801, or at $0800 with the zero before it, so RUN starts it */
} C64Program;

/* Validates a PRG image without loading it. */
C64Result c64_prg_inspect(const void* bytes, size_t length, C64Program* out, C64Error* error);

/* Copies a PRG into RAM, including RAM under ROM and I/O: no chip register is written. For a BASIC
 * program it also sets BASIC's end-of-program pointers, so that RUN works. Call it once
 * c64_machine_basic_ready is true, or starting BASIC will discard the program. out may be NULL.
 * On failure memory is unchanged. */
C64Result c64_machine_load_prg(C64Machine* machine, const void* bytes, size_t length,
                               C64Program* out, C64Error* error);

/* ---- disk images ----
 *
 * A D64 is a 1541 disk of 35, or 40 to 42 tracks, sector by sector, optionally followed by one error
 * code per sector. This reads the directory and files directly from the image. It is not a disk drive: the
 * machine cannot see the disk, and software that loads for itself does not work. */

typedef struct C64Disk C64Disk;

#define C64_DISK_NAME_SIZE 16u
#define C64_DISK_ID_SIZE 5u

typedef enum C64FileType {
    C64_FILE_DEL,
    C64_FILE_SEQ,
    C64_FILE_PRG,
    C64_FILE_USR,
    C64_FILE_REL,
    C64_FILE_UNKNOWN
} C64FileType;

typedef struct C64DiskInfo {
    uint8_t name[C64_DISK_NAME_SIZE]; /* PETSCII, padded with $A0 */
    uint8_t id[C64_DISK_ID_SIZE];     /* the ID, a pad and the DOS type, as a listing shows them */
    unsigned blocks_free;             /* as the block map records it */
    unsigned file_count;
    bool directory_broken; /* the directory's chain is invalid: the listing may be incomplete */
    bool has_error_table;
} C64DiskInfo;

typedef struct C64DiskEntry {
    uint8_t name[C64_DISK_NAME_SIZE]; /* PETSCII, padded with $A0 */
    C64FileType type;
    bool closed;     /* false for a file never closed, listed with '*' */
    bool locked;     /* listed with '<' */
    unsigned blocks; /* as the directory records it, which need not be the chain's length */
} C64DiskEntry;

/* Copies a D64 image; bytes is not retained. On success *out owns the copy and must be passed to
 * c64_disk_close; on failure *out is NULL. 174848 bytes, or 175531 with the error table. The image
 * is never changed. */
C64Result c64_disk_open(const void* bytes, size_t length, C64Disk** out, C64Error* error);
void c64_disk_close(C64Disk* disk); /* NULL is allowed. */
void c64_disk_get_info(const C64Disk* disk, C64DiskInfo* out);
/* Files in directory order, deleted ones left out. False if index is past the last. */
bool c64_disk_get_entry(const C64Disk* disk, unsigned index, C64DiskEntry* out);
/* Follows a file's sector chain and copies its data: for a PRG, the load address and program.
 * *length receives the file's size. With buffer NULL nothing is copied, to ask for the size.
 * Fails on a chain that leaves the disk or loops, on a sector the error table marks bad, and if
 * capacity is too small; buffer may then hold part of the file. */
C64Result c64_disk_read_file(const C64Disk* disk, unsigned index, void* buffer, size_t capacity,
                             size_t* length, C64Error* error);

/* Makes an empty, formatted 35-track D64 the way DOS's NEW does: the BAM with every block free but
 * the directory's, and an empty directory. out must hold C64_DISK_BLANK_SIZE bytes. name is up to
 * 16 characters and id exactly 2, as ASCII: letters become the capitals PETSCII shows, other
 * characters from $20 to $5F stay, and anything else is stored as '?'. A longer name is cut. */
#define C64_DISK_BLANK_SIZE 174848u
C64Result c64_disk_create_blank(const char* name, const char* id, void* out, size_t capacity,
                                C64Error* error);

/* ---- T64 and P00 files ----
 *
 * Both wrap programs that load like a PRG. A P00 holds one, behind a header. A T64 is an archive of
 * several; despite its name it is not a tape signal and needs no datasette. */

#define C64_P00_HEADER_SIZE 26u

/* Checks a P00 header. The PRG it wraps is the bytes from C64_P00_HEADER_SIZE on, for
 * c64_prg_inspect and c64_machine_load_prg. name, which may be NULL, receives the C64 file name,
 * PETSCII padded with $00. */
C64Result c64_p00_inspect(const void* bytes, size_t length, uint8_t name[16], C64Error* error);

typedef struct C64T64 C64T64;

#define C64_T64_NAME_SIZE 24u
#define C64_T64_MAX_SIZE 16777216u /* 16 MiB */

typedef struct C64T64Info {
    uint8_t name[C64_T64_NAME_SIZE]; /* PETSCII, padded with spaces */
    unsigned file_count;
} C64T64Info;

typedef struct C64T64Entry {
    uint8_t name[C64_DISK_NAME_SIZE]; /* PETSCII, padded with spaces */
    uint16_t address;                 /* where it loads */
    size_t length;                    /* bytes of data, without the load address */
} C64T64Entry;

/* Copies a T64; bytes is not retained. On success *out owns the copy and must be passed to
 * c64_t64_close; on failure *out is NULL. Many T64 files record wrong end addresses, so a file's
 * length is taken from where the next one starts. */
C64Result c64_t64_open(const void* bytes, size_t length, C64T64** out, C64Error* error);
void c64_t64_close(C64T64* archive); /* NULL is allowed. */
void c64_t64_get_info(const C64T64* archive, C64T64Info* out);
/* Files in directory order, free slots and memory snapshots left out. False past the last. */
bool c64_t64_get_entry(const C64T64* archive, unsigned index, C64T64Entry* out);
/* Writes a file as a PRG image: its load address, then its data. *length receives the size. With
 * buffer NULL nothing is written, to ask for the size. Fails for a file whose data is not inside
 * the archive, and if capacity is too small. */
C64Result c64_t64_read_file(const C64T64* archive, unsigned index, void* buffer, size_t capacity,
                            size_t* length, C64Error* error);

/* Publishes each completed frame to frames, which is borrowed and must outlive the machine or be
 * replaced first. NULL stops publishing. */
void c64_machine_set_frame_exchange(C64Machine* machine, C64FrameExchange* frames);
/* Writes the SID's output to audio at sample_rate samples per emulated second. audio is borrowed
 * and must outlive the machine or be replaced first; NULL or a rate of 0 stops output. The rate may
 * be changed at any time, for instance slightly, to track the audio device's clock. */
void c64_machine_set_audio(C64Machine* machine, C64Audio* audio, uint32_t sample_rate);
/* Silences voices (bits 0 to 2) in what is heard. Programs cannot tell. */
void c64_machine_set_voice_mute(C64Machine* machine, unsigned voices);
/* Which colors the sixteen C64 colors are drawn with. Emulation is unaffected. */
void c64_machine_set_palette(C64Machine* machine, C64Palette palette);

/* Runs exactly count CPU cycles. Fails if the machine is off. Never allocates. */
C64Result c64_machine_run_cycles(C64Machine* machine, uint64_t count, C64Error* error);

/* NULL removes the hook. */
void c64_machine_set_cycle_hook(C64Machine* machine, C64CycleHook hook, void* context);

void c64_machine_get_snapshot(const C64Machine* machine, C64MachineSnapshot* out);

/* ---- save states ----
 *
 * A state is a self-contained, versioned byte string: a header and a list of sections, each with
 * its own version and CRC-32. It holds everything the machine is in the middle of, so it can be
 * saved and loaded at any cycle, mid-instruction and mid-frame included (see docs/save-states.md).
 * It does not hold what the host owns: pressed keys and joystick switches, the palette, the audio
 * sample rate and muted voices, and the frame and audio buffers.
 *
 * The core touches no files: the caller moves the bytes. Threading: saving and loading are
 * machine operations, so only the machine's owner may call them. c64_state_inspect touches no
 * machine and may be called from any thread. */

/* The most thumbnail bytes a state may carry. */
#define C64_STATE_MAX_THUMBNAIL 1048576u
#define C64_STATE_FORMAT_VERSION 1u

/* What a state says about itself, without loading it. */
typedef struct C64StateInfo {
    uint16_t format_version;
    C64MachineModel model;                    /* the machine it was saved from */
    C64Cycle cycles;                          /* master cycles since power on, when it was saved */
    uint8_t fingerprints[3][C64_SHA256_SIZE]; /* of the BASIC, KERNAL and character ROMs, indexed by
                                                 C64FirmwareRole */
    const uint8_t* thumbnail; /* NULL if there is none; points into the bytes passed in */
    size_t thumbnail_length;
} C64StateInfo;

/* Checks the container (magic, version, lengths, CRCs, sections) and describes it. Does not check
 * the contents of the chips; only a load does. Returns C64_RESULT_UNSUPPORTED_FORMAT for bytes
 * that are not a state or are from an unsupported format version, C64_RESULT_CORRUPT_DATA for a
 * damaged or truncated one. */
C64Result c64_state_inspect(const void* bytes, size_t length, C64StateInfo* out, C64Error* error);

/* The exact size of the state c64_machine_save_state would write, or 0 if the machine is off or
 * the thumbnail is too long, or a drive is attached. thumbnail_length may be 0. */
size_t c64_machine_state_size(const C64Machine* machine, size_t thumbnail_length);

/* Writes the machine's state to out, which has room for capacity bytes (use the size above), and
 * the number of bytes to *written. thumbnail is stored as given and may be NULL when
 * thumbnail_length is 0; the core does not look inside it. Fails if the machine is off. The machine
 * is not changed. */
C64Result c64_machine_save_state(const C64Machine* machine, const void* thumbnail,
                                 size_t thumbnail_length, void* out, size_t capacity,
                                 size_t* written, C64Error* error);

/* Replaces the machine's state with a saved one, and powers it on if it was off. All checks happen
 * first: on any failure the machine is exactly as it was. The machine must have the same video
 * standard and SID model as the state, and the same three ROMs loaded (by fingerprint):
 * C64_RESULT_INCOMPATIBLE otherwise, and C64_RESULT_MISSING_FIRMWARE if a ROM is not loaded.
 * Damaged states give C64_RESULT_CORRUPT_DATA. The bytes are not retained.
 *
 * Afterwards the caller should clear its audio ring (what was queued belongs to the old moment).
 * The first frame after a load may be partly stale: it is drawn from the next cycle on. */
C64Result c64_machine_load_state(C64Machine* machine, const void* bytes, size_t length,
                                 C64Error* error);

/* ---- debugger ----
 *
 * Machine operations like the rest: only the owner calls them. Everything is returned as copies.
 * Reading never has side effects. Breakpoints and capture settings are not part of a save state
 * and last as long as the machine does. */

/* The most cycles of history c64_machine_read_trace can give. */
#define C64_TRACE_CAPACITY 4096u

#define C64_CAPTURE_TRACE 0x01u   /* keep the last C64_TRACE_CAPACITY cycles */
#define C64_CAPTURE_OVERLAY 0x02u /* tint published frames by what the bus did in each cycle */

/* What a 4 KiB page reads from. */
typedef enum C64MemoryTarget {
    C64_TARGET_RAM,
    C64_TARGET_BASIC,
    C64_TARGET_KERNAL,
    C64_TARGET_CHARGEN,
    C64_TARGET_IO,
    C64_TARGET_CARTRIDGE,
    C64_TARGET_OPEN
} C64MemoryTarget;

typedef enum C64MemoryView {
    C64_VIEW_CPU, /* what the CPU sees under the current banking */
    C64_VIEW_RAM  /* the RAM, whatever is mapped over it */
} C64MemoryView;

typedef struct C64CpuDebug {
    C64Word pc; /* where the CPU is fetching; between two instructions, the next one */
    /* Where the instruction under way starts, or the next one does: what a listing should show.
     * Not known for an instruction already under way when a state was loaded. */
    C64Word instruction_address;
    C64Byte a, x, y, sp, p;
    C64Byte instruction_cycle; /* 0 between two instructions */
    bool jammed;
    C64Byte port_direction, port_data; /* the 6510 port at $00 and $01 */
} C64CpuDebug;

typedef struct C64BankDebug {
    bool loram, hiram, charen, game, exrom;
    C64Byte pages[16]; /* a C64MemoryTarget for reads of each 4 KiB page */
} C64BankDebug;

#define C64_VIC_REGISTERS 47u

typedef struct C64VicDebug {
    C64Word line;
    C64Byte cycle;
    C64Byte registers[C64_VIC_REGISTERS];  /* as read at $D000 to $D02E */
    C64Word bank, screen, charset, bitmap; /* addresses the chip fetches from */
    C64Word vc, vc_base;
    C64Byte rc;
    C64Byte sprite_dma; /* a bit per sprite being fetched */
    bool ba, irq, bad_line, display_state;
} C64VicDebug;

typedef struct C64CiaDebug {
    C64Byte port_a, port_b; /* the levels on the pins */
    C64Byte ddr_a, ddr_b;
    C64Word timer_a, latch_a, timer_b, latch_b;
    C64Byte control_a, control_b;
    C64Byte flags, mask; /* interrupt data and mask */
    bool irq;
    C64Byte time[4], alarm[4]; /* BCD tenths, seconds, minutes, hours */
} C64CiaDebug;

typedef struct C64VoiceDebug {
    C64Word frequency, pulse_width;
    C64Byte control, attack_decay, sustain_release;
    C64Byte level; /* the envelope */
    C64Byte phase; /* 0 attack, 1 decay and sustain, 2 release */
} C64VoiceDebug;

typedef struct C64SidDebug {
    C64VoiceDebug voices[3];
    C64Word cutoff;
    C64Byte routing, mode_volume; /* $D417 and $D418 */
} C64SidDebug;

/* The serial bus as the C64 drives it: true where it pulls a line low. */
typedef struct C64IecDebug {
    bool atn, clock, data;
} C64IecDebug;

typedef struct C64DebugState {
    C64Cycle cycles;
    C64CpuDebug cpu;
    C64BankDebug bank;
    C64VicDebug vic;
    C64CiaDebug cia[2];
    C64SidDebug sid;
    C64IecDebug iec;
} C64DebugState;

void c64_machine_get_debug_state(const C64Machine* machine, C64DebugState* out);

/* Copies count bytes from address on, wrapping at $FFFF. */
void c64_machine_read_memory(const C64Machine* machine, C64MemoryView view, C64Word address,
                             uint8_t* out, size_t count);
/* In the CPU's view this is a CPU write: under a ROM it reaches the RAM, and in the I/O area it
 * changes a chip register, with whatever that causes. */
void c64_machine_write_memory(C64Machine* machine, C64MemoryView view, C64Word address,
                              uint8_t value);

typedef struct C64Instruction {
    C64Word address;
    C64Byte length; /* 1 to 3 */
    C64Byte bytes[3];
    bool official; /* a documented opcode */
    /* "LDA $1234,X"; undocumented mnemonics start with '*', and some end with a note such as
     * " ; unstable" */
    char text[24];
} C64Instruction;

/* Decodes count instructions, one after another, from address on in the view: what the CPU sees,
 * or the RAM under the ROMs and I/O. */
void c64_machine_disassemble(const C64Machine* machine, C64MemoryView view, C64Word address,
                             C64Instruction* out, size_t count);

/* A breakpoint stops c64_machine_run_debug when the CPU arrives at the address between two
 * instructions, before running what is there. An interrupt that is due at that moment is taken
 * first, so the same breakpoint stops again when it returns. */
void c64_machine_set_breakpoint(C64Machine* machine, C64Word address, bool enabled);
void c64_machine_clear_breakpoints(C64Machine* machine);

/* What a conditional breakpoint looks at, and how it compares. */
typedef enum C64ConditionSource {
    C64_IF_ALWAYS, /* no condition */
    C64_IF_A,
    C64_IF_X,
    C64_IF_Y,
    C64_IF_SP,
    C64_IF_P,
    C64_IF_MEMORY /* the byte at address, as the CPU sees it */
} C64ConditionSource;

typedef enum C64Comparison { C64_EQUAL, C64_NOT_EQUAL, C64_LESS, C64_GREATER } C64Comparison;

typedef struct C64Condition {
    C64ConditionSource source;
    C64Comparison comparison;
    C64Word address; /* for C64_IF_MEMORY */
    C64Byte value;
} C64Condition;

/* The most breakpoints that can have a condition at once. */
#define C64_MAX_CONDITIONS 64u

/* Makes the breakpoint at address stop only when the condition holds; C64_IF_ALWAYS or NULL takes
 * the condition away, as removing the breakpoint does. False if there is no breakpoint there or
 * the table is full. */
bool c64_machine_set_breakpoint_condition(C64Machine* machine, C64Word address,
                                          const C64Condition* condition);

#define C64_BREAK_IRQ 0x01u /* BRK uses the same vector and stops too */
#define C64_BREAK_NMI 0x02u

/* Stops c64_machine_run_debug at the first instruction of an interrupt handler (a combination of
 * C64_BREAK_*), and at the first instruction boundary after the VIC-II starts raster_line. 0 and
 * -1 turn them off. */
void c64_machine_set_event_breaks(C64Machine* machine, unsigned interrupts, int raster_line);

/* A watchpoint stops c64_machine_run_debug after the instruction (or interrupt sequence) in which
 * the CPU read or wrote the address. Every bus access counts, instruction fetches and the dummy
 * accesses of the 6502 included; the processor port at $0000 and $0001 is inside the CPU and
 * never does. */
#define C64_WATCH_READ 0x01u
#define C64_WATCH_WRITE 0x02u

/* access is a combination of C64_WATCH_*; 0 removes the watchpoint. */
void c64_machine_set_watchpoint(C64Machine* machine, C64Word address, unsigned access);
void c64_machine_clear_watchpoints(C64Machine* machine);

/* The access that last stopped the machine. */
typedef struct C64WatchHit {
    C64Word address;
    C64Byte value;
    bool write;
    C64Word instruction_address; /* the instruction that made it */
} C64WatchHit;

void c64_machine_get_watch_hit(const C64Machine* machine, C64WatchHit* out);

typedef enum C64Stop {
    C64_STOP_NONE, /* ran all the cycles asked for */
    C64_STOP_BREAKPOINT,
    C64_STOP_STEP, /* a step over or a run to an address finished */
    C64_STOP_WATCHPOINT,
    C64_STOP_IRQ,
    C64_STOP_NMI,
    C64_STOP_RASTER
} C64Stop;

/* Like c64_machine_run_cycles, but returns early at a breakpoint, a watchpoint or the end of a
 * step over.
 * stop, which may not be NULL, says why it returned. */
C64Result c64_machine_run_debug(C64Machine* machine, uint64_t count, C64Stop* stop,
                                C64Error* error);

/* Runs to the next instruction boundary: one instruction, or the rest of the one under way, or an
 * interrupt sequence, with any cycles the VIC-II holds the CPU for. A jammed CPU runs one cycle. */
C64Result c64_machine_step(C64Machine* machine, C64Error* error);

/* Makes the CPU fetch its next instruction from address. One in the middle of running is first
 * run to its end (a few cycles pass), as the CPU cannot drop it half done. Nothing is pushed: the
 * registers and the stack stay as they were, so a program that returns with RTS returns to
 * wherever the stack says. C64_RESULT_INVALID_STATE if the machine is off or the CPU is jammed. */
C64Result c64_machine_jump(C64Machine* machine, C64Word address, C64Error* error);

/* Sets A, X, Y, SP and the flags. An instruction in the middle of running is first run to its end,
 * as c64_machine_jump does. C64_RESULT_INVALID_STATE if the machine is off or the CPU is jammed.
 * The program counter is c64_machine_jump's. */
C64Result c64_machine_set_registers(C64Machine* machine, C64Byte a, C64Byte x, C64Byte y,
                                    C64Byte sp, C64Byte p, C64Error* error);

/* Runs until the VIC-II finishes a video frame, or stops earlier as c64_machine_run_debug does.
 * stop may not be NULL. */
C64Result c64_machine_run_frame(C64Machine* machine, C64Stop* stop, C64Error* error);

/* If the CPU is about to run a JSR, arranges for c64_machine_run_debug to stop when it has returned
 * and gives true. Otherwise gives false: a single step does the same. */
bool c64_machine_begin_step_over(C64Machine* machine);
/* Arranges for c64_machine_run_debug to stop (C64_STOP_STEP) after the RTS or RTI that leaves the
 * routine the CPU is in, going by the stack pointer now. It replaces a step over, and
 * c64_machine_cancel_step_over drops it. False if the machine is off. */
bool c64_machine_begin_step_out(C64Machine* machine);
/* Arranges for c64_machine_run_debug to stop (C64_STOP_STEP) when the CPU next arrives at address.
 * It replaces a step over, and c64_machine_cancel_step_over drops it. */
void c64_machine_run_to(C64Machine* machine, C64Word address);
void c64_machine_cancel_step_over(C64Machine* machine);

/* A combination of C64_CAPTURE_*; 0 (the default) costs nothing while running. */
void c64_machine_set_debug_capture(C64Machine* machine, unsigned capture);
/* Writes up to count of the most recent cycles, oldest first, and returns how many. Only cycles
 * run while C64_CAPTURE_TRACE was set are there. */
size_t c64_machine_read_trace(const C64Machine* machine, C64CycleTrace* out, size_t count);

#endif
