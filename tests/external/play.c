/* Runs a program with scripted input on the user's firmware and captures what is on screen.
 *
 * usage: c64_play ROM_DIRECTORY FILE [--ntsc] [--drive] [--disk D64 | --blank] [--protect] [--start ADDRESS]
 *                   STEP...
 *
 * FILE is a PRG or P00, or a D64 or T64, whose first program is used. It is copied into memory and
 * RUN is typed; with --start (hexadecimal) the CPU goes to that address instead, for a program that
 * would start itself while a disk drive loaded it. FILE may be - to run the machine as it boots,
 * with nothing loaded. --drive attaches a 1541 with ROM_DIRECTORY/drive1541/1541.rom, and --disk puts
 * a D64 in it, or --blank an empty one that is not saved (either implies --drive), write-protected
 * with --protect; the drive's disk is written
 * back to the file when the run ends if it changed, unless it is protected. The steps run in order:
 *
 *   wait=FRAMES     run that many video frames
 *   joy1=SWITCHES   hold the joystick in port 1 (or joy2): 1 up, 2 down, 4 left, 8 right, 16 fire,
 *                   added together; 0 lets go
 *   down=KEY        press the key with that C64Key number; up=KEY releases it
 *   type=TEXT       type it on the keyboard, | being Return; waits until it has all been taken
 *   savestate=FILE  write a save state to FILE (loadstate=FILE restores it)
 *   insert=D64      put that disk in the drive while it runs (eject=1 takes it out)
 *   text=1          print the text screen, and where the drive's CPU is if there is a drive
 *   bmp=FILE        save the picture and print where the CPU is
 *   wav=FILE        save the sound since the program started, or since the last wav, as a mono
 *                   16-bit file at 48000 samples a second */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine/machine_internal.h"
#include "prg.h"
#include "roms.h"

#define BOOT_CYCLES 3000000u
#define SAMPLE_RATE 48000u
#define RING_SAMPLES (1u << 16)
#define C64_DRIVE_DISK_BYTES (768u * 256u)

static uint8_t image[1u << 20];
static uint8_t program[65536 + 2];
static C64Audio* ring;
static int16_t* sound;
static size_t sound_length;
static size_t sound_capacity;

/* Moves what the SID made into `sound`. Called after every frame, before the ring can fill. */
static bool collect_sound(void) {
    int16_t chunk[4096];
    size_t count;

    while ((count = c64_audio_read(ring, chunk, 4096)) > 0) {
        if (sound_length + count > sound_capacity) {
            const size_t capacity = sound_capacity == 0 ? 1u << 20 : sound_capacity * 2;
            int16_t* grown = realloc(sound, capacity * sizeof *sound);
            if (grown == NULL) {
                return false;
            }
            sound = grown;
            sound_capacity = capacity;
        }
        memcpy(sound + sound_length, chunk, count * sizeof *chunk);
        sound_length += count;
    }
    return true;
}

static void put_u32(uint8_t* at, uint32_t value) {
    for (unsigned i = 0; i < 4; i++) {
        at[i] = (uint8_t)(value >> (8 * i));
    }
}

static bool save_sound(const char* path) {
    /* RIFF/WAVE, PCM, one channel, 16 bits; the lengths and the rate are filled in below. */
    uint8_t header[44] = { 'R', 'I', 'F', 'F', 0,  0, 0,   0,   'W', 'A', 'V', 'E', 'f', 'm', 't',
                           ' ', 16,  0,   0,   0,  1, 0,   1,   0,   0,   0,   0,   0,   0,   0,
                           0,   0,   2,   0,   16, 0, 'd', 'a', 't', 'a', 0,   0,   0,   0 };
    const uint32_t bytes = (uint32_t)(sound_length * 2);
    FILE* file = fopen(path, "wb");
    bool saved = file != NULL && collect_sound();

    if (saved) {
        put_u32(header + 4, 36 + bytes);
        put_u32(header + 24, SAMPLE_RATE);
        put_u32(header + 28, SAMPLE_RATE * 2);
        put_u32(header + 40, bytes);
        saved = fwrite(header, 1, sizeof header, file) == sizeof header;
        /* 16-bit little-endian, whatever the host is. */
        for (size_t i = 0; saved && i < sound_length; i++) {
            const uint8_t pair[2] = { (uint8_t)(sound[i] & 0xFF),
                                      (uint8_t)((sound[i] >> 8) & 0xFF) };
            saved = fwrite(pair, 1, 2, file) == 2;
        }
    }
    if (file != NULL) {
        saved = fclose(file) == 0 && saved;
    }
    (void)printf("%s: %zu samples\n", path, sound_length);
    sound_length = 0;
    return saved;
}

static size_t read_file(const char* path, uint8_t* out, size_t capacity) {
    FILE* file = fopen(path, "rb");
    size_t length = 0;

    if (file != NULL) {
        length = fread(out, 1, capacity, file);
        (void)fclose(file);
    }
    return length;
}

static bool has_suffix(const char* path, const char* lower, const char* upper) {
    const size_t length = strlen(path);
    const size_t suffix = strlen(lower);

    return length >= suffix && (strcmp(path + length - suffix, lower) == 0 ||
                                strcmp(path + length - suffix, upper) == 0);
}

static size_t from_disk(size_t length, C64Error* error) {
    C64Disk* disk = NULL;
    C64DiskEntry entry;
    size_t found = 0;

    if (c64_disk_open(image, length, &disk, error) != C64_RESULT_OK) {
        return 0;
    }
    for (unsigned i = 0; found == 0 && c64_disk_get_entry(disk, i, &entry); i++) {
        if (entry.type == C64_FILE_PRG && entry.blocks != 0 &&
            c64_disk_read_file(disk, i, program, sizeof program, &found, error) != C64_RESULT_OK) {
            found = 0;
        }
    }
    c64_disk_close(disk);
    return found;
}

static size_t from_archive(size_t length, C64Error* error) {
    C64T64* archive = NULL;
    size_t found = 0;

    if (c64_t64_open(image, length, &archive, error) != C64_RESULT_OK) {
        return 0;
    }
    if (c64_t64_read_file(archive, 0, program, sizeof program, &found, error) != C64_RESULT_OK) {
        found = 0;
    }
    c64_t64_close(archive);
    return found;
}

/* The PRG image of the file, or of the first program in it. 0 with a message if there is none. */
static size_t read_program(const char* path) {
    C64Error error = { 0 };
    const size_t length = read_file(path, image, sizeof image);
    size_t found = 0;

    if (has_suffix(path, ".d64", ".D64")) {
        found = from_disk(length, &error);
    } else if (has_suffix(path, ".t64", ".T64")) {
        found = from_archive(length, &error);
    } else {
        size_t skip = 0;
        if (has_suffix(path, ".p00", ".P00") &&
            c64_p00_inspect(image, length, NULL, &error) == C64_RESULT_OK) {
            skip = C64_P00_HEADER_SIZE;
        }
        if (length - skip <= sizeof program) {
            found = length - skip;
            memcpy(program, image + skip, found);
        }
    }
    if (found < 3) {
        (void)fprintf(stderr, "no program in %s %s\n", path, error.message);
        return 0;
    }
    return found;
}

/* Puts RUN and Return in the KERNAL's keyboard buffer. */
static void type_run(C64Machine* machine) {
    static const char command[] = "RUN\r";

    for (unsigned i = 0; i < sizeof command - 1; i++) {
        c64_machine_poke(machine, (C64Word)(KEY_BUFFER + i), (C64Byte)command[i]);
    }
    c64_machine_poke(machine, KEY_COUNT, (C64Byte)(sizeof command - 1));
}

static bool insert_blank(C64Machine* machine, bool protect) {
    static uint8_t disk[C64_DISK_BLANK_SIZE];
    C64Error error = { 0 };

    if (c64_disk_create_blank("BLANK", "00", disk, sizeof disk, &error) != C64_RESULT_OK ||
        c64_machine_insert_disk(machine, disk, sizeof disk, protect, &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "blank disk: %s\n", error.message);
        return false;
    }
    return true;
}

static bool insert_disk(C64Machine* machine, const char* path, bool protect) {
    static uint8_t disk[C64_DRIVE_DISK_BYTES];
    C64Error error = { 0 };
    const size_t length = read_file(path, disk, sizeof disk);

    if (c64_machine_insert_disk(machine, disk, length, protect, &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "%s: %s\n", path, error.message);
        return false;
    }
    return true;
}

/* What the drive wrote goes back to the file. */
static void save_disk(C64Machine* machine, const char* path) {
    static uint8_t disk[C64_DRIVE_DISK_BYTES];
    C64DriveStatus status;
    C64Error error = { 0 };
    size_t length = 0;

    c64_machine_get_drive_status(machine, &status);
    if (!status.modified || status.write_protected ||
        c64_machine_read_disk_image(machine, disk, sizeof disk, &length, &error) != C64_RESULT_OK) {
        return;
    }
    FILE* file = fopen(path, "wb");
    if (file != NULL) {
        (void)fwrite(disk, 1, length, file);
        (void)fclose(file);
        (void)printf("%s: written, %zu bytes\n", path, length);
    }
}

/* Types through the KERNAL's keyboard buffer, which holds ten characters: waits a frame whenever it
 * is full. */
static bool type_text(C64Machine* machine, const char* text) {
    C64Error error = { 0 };
    C64Stop why;

    for (; *text != '\0'; text++) {
        while (c64_machine_peek(machine, KEY_COUNT) >= 10) {
            if (c64_machine_run_frame(machine, &why, &error) != C64_RESULT_OK) {
                return false;
            }
        }
        const unsigned count = c64_machine_peek(machine, KEY_COUNT);
        char key = *text == '|' ? '\r' : *text;
        if (key >= 'a' && key <= 'z') {
            key = (char)(key - 'a' + 'A'); /* the keyboard is in its upper-case mode */
        }
        c64_machine_poke(machine, (C64Word)(KEY_BUFFER + count), (C64Byte)key);
        c64_machine_poke(machine, KEY_COUNT, (C64Byte)(count + 1));
    }
    return true;
}

/* The screen as text, from screen RAM at $0400: letters are codes 1-26, the rest is ASCII. */
static void print_screen(C64Machine* machine) {
    C64DriveStatus drive;

    for (unsigned row = 0; row < 25; row++) {
        char line[41];
        unsigned length = 0;

        for (unsigned column = 0; column < 40; column++) {
            const C64Byte code = c64_machine_peek(machine, (C64Word)(0x0400 + row * 40 + column));
            const C64Byte plain = code & 0x7F;
            line[column] = plain == 0                    ? '@'
                           : plain <= 26                 ? (char)('A' + plain - 1)
                           : (plain >= 32 && plain < 64) ? (char)plain
                                                         : ' ';
            if (line[column] != ' ') {
                length = column + 1;
            }
        }
        line[length] = '\0';
        (void)printf("%s\n", line);
    }
    c64_machine_get_drive_status(machine, &drive);
    if (drive.attached) {
        (void)printf("drive: pc $%04X, %llu cycles, led %d, motor %d, track %u, disk %d%s%s\n",
                     drive.pc, (unsigned long long)drive.cycles, drive.led, drive.motor,
                     drive.track, drive.disk, drive.write_protected ? " protected" : "",
                     drive.modified ? " modified" : "");
    }
}

static bool save_picture(C64Machine* machine, C64FrameExchange* frames, const char* path) {
    C64DebugState state;
    C64VideoFrame frame;
    bool saved = false;

    c64_machine_get_debug_state(machine, &state);
    (void)printf("%s: pc $%04X\n", path, state.cpu.pc);
    if (c64_frames_acquire(frames, &frame)) {
        saved = write_bmp(path, &frame) != 0;
        c64_frames_release(frames);
    }
    return saved;
}

static uint8_t state_buffer[2u << 20];

static bool save_state(C64Machine* machine, const char* path) {
    C64Error error = { 0 };
    size_t length = 0;
    FILE* file;

    if (c64_machine_save_state(machine, NULL, 0, state_buffer, sizeof state_buffer, &length,
                               &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "save state: %s\n", error.message);
        return false;
    }
    file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    (void)fwrite(state_buffer, 1, length, file);
    return fclose(file) == 0;
}

static bool load_state(C64Machine* machine, const char* path) {
    C64Error error = { 0 };
    const size_t length = read_file(path, state_buffer, sizeof state_buffer);

    if (c64_machine_load_state(machine, state_buffer, length, &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "load state: %s\n", error.message);
        return false;
    }
    return true;
}

static bool run_step(C64Machine* machine, C64FrameExchange* frames, const char* step) {
    C64Error error = { 0 };
    const char* value = strchr(step, '=');

    if (value == NULL) {
        return false;
    }
    value++;
    const unsigned long number = strtoul(value, NULL, 10);
    if (strncmp(step, "wait=", 5) == 0) {
        for (unsigned long i = 0; i < number; i++) {
            C64Stop why;
            if (c64_machine_run_frame(machine, &why, &error) != C64_RESULT_OK) {
                return false;
            }
            if (!collect_sound()) {
                return false;
            }
        }
        return true;
    }
    if (strncmp(step, "joy1=", 5) == 0 || strncmp(step, "joy2=", 5) == 0) {
        c64_machine_set_joystick(machine, (unsigned)(step[3] - '0'), (unsigned)number);
    } else if (strncmp(step, "down=", 5) == 0) {
        c64_machine_set_key(machine, (C64Key)number, true);
    } else if (strncmp(step, "up=", 3) == 0) {
        c64_machine_set_key(machine, (C64Key)number, false);
    } else if (strncmp(step, "type=", 5) == 0) {
        return type_text(machine, value);
    } else if (strncmp(step, "text=", 5) == 0) {
        print_screen(machine);
    } else if (strncmp(step, "savestate=", 10) == 0 || strncmp(step, "loadstate=", 10) == 0) {
        return step[0] == 's' ? save_state(machine, value) : load_state(machine, value);
    } else if (strncmp(step, "insert=", 7) == 0) {
        return insert_disk(machine, value, false);
    } else if (strncmp(step, "eject=", 6) == 0) {
        c64_machine_eject_disk(machine);
    } else if (strncmp(step, "wav=", 4) == 0) {
        return save_sound(value);
    } else if (strncmp(step, "bmp=", 4) == 0) {
        return save_picture(machine, frames, value);
    } else {
        return false;
    }
    return true;
}

int main(int argc, char** argv) {
    C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };
    C64Machine* machine = NULL;
    C64FrameExchange* frames = NULL;
    C64Error error = { 0 };
    const char* start = NULL;
    bool drive = false;
    const char* disk_path = NULL;
    bool protect = false;
    bool blank = false;
    int next = 3;
    int status = EXIT_FAILURE;

    for (; next < argc && strncmp(argv[next], "--", 2) == 0; next++) {
        if (strcmp(argv[next], "--ntsc") == 0) {
            model.video_standard = C64_VIDEO_NTSC;
        } else if (strcmp(argv[next], "--drive") == 0) {
            drive = true;
        } else if (strcmp(argv[next], "--disk") == 0 && next + 1 < argc) {
            drive = true;
            disk_path = argv[++next];
        } else if (strcmp(argv[next], "--blank") == 0) {
            drive = true;
            blank = true;
        } else if (strcmp(argv[next], "--protect") == 0) {
            protect = true;
        } else if (strcmp(argv[next], "--start") == 0 && next + 1 < argc) {
            start = argv[++next];
        } else {
            (void)fprintf(stderr, "unknown option %s\n", argv[next]);
            return EXIT_FAILURE;
        }
    }
    if (argc < 3) {
        (void)fprintf(stderr, "usage: c64_play ROM_DIRECTORY FILE [options] STEP...\n");
        return EXIT_FAILURE;
    }
    const bool nothing = strcmp(argv[2], "-") == 0;
    const size_t length = nothing ? 0 : read_program(argv[2]);
    if ((length != 0 || nothing) && c64_machine_create(&model, &machine, &error) == C64_RESULT_OK &&
        c64_frames_create(&frames, &error) == C64_RESULT_OK && load_roms(machine, argv[1]) &&
        (!drive || load_drive(machine, argv[1])) &&
        c64_machine_power_on(machine, &error) == C64_RESULT_OK) {
        if (blank && !insert_blank(machine, protect)) {
            c64_machine_destroy(machine);
            return EXIT_FAILURE;
        }
        if (disk_path != NULL && !insert_disk(machine, disk_path, protect)) {
            c64_machine_destroy(machine);
            return EXIT_FAILURE;
        }
        c64_machine_set_frame_exchange(machine, frames);
        (void)c64_machine_run_cycles(machine, BOOT_CYCLES, &error);
        /* Only now: the boot is longer than the ring is. */
        if (c64_audio_create(RING_SAMPLES, &ring, &error) != C64_RESULT_OK) {
            c64_machine_destroy(machine);
            return EXIT_FAILURE;
        }
        c64_machine_set_audio(machine, ring, SAMPLE_RATE);
        if (nothing ||
            c64_machine_load_prg(machine, program, length, NULL, &error) == C64_RESULT_OK) {
            if (nothing) {
                /* just the machine as it boots */
            } else if (start != NULL) {
                M6502State cpu;
                m6502_get_state(machine->cpu, &cpu);
                cpu.pc = (uint16_t)strtoul(start, NULL, 16);
                m6502_set_state(machine->cpu, &cpu);
            } else {
                type_run(machine);
            }
            status = EXIT_SUCCESS;
            while (next < argc && status == EXIT_SUCCESS) {
                if (!run_step(machine, frames, argv[next])) {
                    (void)fprintf(stderr, "bad step %s\n", argv[next]);
                    status = EXIT_FAILURE;
                }
                next++;
            }
        }
    }
    if (error.message[0] != '\0') {
        (void)fprintf(stderr, "%s\n", error.message);
    }
    if (disk_path != NULL && machine != NULL) {
        save_disk(machine, disk_path);
    }
    c64_machine_destroy(machine);
    c64_frames_destroy(frames);
    c64_audio_destroy(ring);
    free(sound);
    return status;
}
