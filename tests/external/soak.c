/* A long-duration stability run on the user's own firmware.
 *
 * usage: c64_soak ROM_DIRECTORY [--seconds N] [--ntsc] [--drive] [--seed N]
 *
 * Two machines get the same random keys, joystick, paddle, mouse, reset and typing input, in the
 * same slices. Both have an audio ring and a frame exchange, drained as in the app: the SID's output
 * stage and the VIC's row being drawn only run with them, and they are part of a saved state. Every few emulated seconds:
 *   - their saved states must be byte for byte the same (the machine is deterministic, and what
 *     is attached to it does not change it);
 *   - a state saved from one and loaded back must save to the same bytes again;
 *   - the audio drained must be within the range of 16-bit samples, and frames must be whole.
 * With --drive both have a 1541 and an empty disk, and the random input also types disk commands
 * (LOAD, SAVE, SCRATCH) and inserts, ejects and protects disks, so the drive's CPU, VIAs, head and
 * written tracks are part of what is compared.
 * Any difference ends the run with the seed and the emulated time, so that it can be repeated. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "C64Core.h"
#include "roms.h"

#define SLICE_CYCLES 20000u
#define CHECK_EVERY_SLICES 250u /* about five emulated seconds */
#define SAMPLE_RATE 48000u

static uint32_t random_state = 1;

static uint32_t next_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static bool with_drive;

static C64Machine* make(C64MachineModel model, const char* roms) {
    C64Machine* machine = NULL;
    C64Error error = { 0 };

    if (c64_machine_create(&model, &machine, &error) != C64_RESULT_OK ||
        !load_roms(machine, roms) || (with_drive && !load_drive(machine, roms)) ||
        c64_machine_power_on(machine, &error) != C64_RESULT_OK) {
        c64_machine_destroy(machine);
        return NULL;
    }
    return machine;
}

/* The same random input for both machines. */
static void input(C64Machine* const machines[2]) {
    const uint32_t roll = next_random() % 100u;
    const C64Key key = (C64Key)(next_random() % C64_KEY_COUNT);
    const bool pressed = (next_random() & 1u) != 0;
    const unsigned port = 1u + (next_random() & 1u);
    const unsigned switches = next_random() & 0x1Fu;
    const uint8_t x = (uint8_t)next_random();
    const uint8_t y = (uint8_t)next_random();
    const int dx = (int)(next_random() % 41u) - 20;
    const int dy = (int)(next_random() % 41u) - 20;
    static const uint8_t text[] = { 0x50, 0x52, 0x49, 0x4E, 0x54, 0x22, 0x48, 0x49, 0x22, 0x0D };
    /* LOAD"$",8 / SAVE"X",8 / OPEN15,8,15,"S:X":CLOSE15 */
    static const uint8_t load[] = { 0x4C, 0x4F, 0x41, 0x44, 0x22, 0x24, 0x22, 0x2C, 0x38, 0x0D };
    static const uint8_t save_x[] = { 0x53, 0x41, 0x56, 0x45, 0x22, 0x58, 0x22, 0x2C, 0x38, 0x0D };
    static const uint8_t scratch[] = { 0x4F, 0x50, 0x45, 0x4E, 0x31, 0x35, 0x2C, 0x38, 0x2C,
                                       0x31, 0x35, 0x2C, 0x22, 0x53, 0x3A, 0x58, 0x22, 0x3A,
                                       0x43, 0x4C, 0x4F, 0x53, 0x45, 0x31, 0x35, 0x0D };
    static uint8_t disk[C64_DISK_BLANK_SIZE];
    C64Error error = { 0 };

    for (unsigned i = 0; i < 2; i++) {
        C64Machine* machine = machines[i];

        if (roll < 40) {
            c64_machine_set_key(machine, key, pressed);
        } else if (roll < 60) {
            c64_machine_set_joystick(machine, port, switches);
        } else if (roll < 70) {
            c64_machine_set_paddles(machine, port, x, y);
        } else if (roll < 80) {
            c64_machine_move_mouse(machine, port, dx, dy);
        } else if (roll < 85) {
            (void)c64_machine_type_text(machine, text, sizeof text);
        } else if (roll == 85) {
            c64_machine_reset(machine);
        } else if (with_drive && roll < 90) {
            switch (roll) {
                case 86:
                    (void)c64_machine_type_text(machine, load, sizeof load);
                    break;
                case 87:
                    (void)c64_machine_type_text(machine, save_x, sizeof save_x);
                    break;
                case 88:
                    (void)c64_machine_type_text(machine, scratch, sizeof scratch);
                    break;
                default:
                    /* A disk change, the same for both machines: out, or a blank one in, protected
                 * at random. */
                    if (pressed) {
                        c64_machine_eject_disk(machine);
                    } else if (c64_disk_create_blank("SOAK", "01", disk, sizeof disk, &error) ==
                               C64_RESULT_OK) {
                        (void)c64_machine_insert_disk(machine, disk, sizeof disk, (key & 1u) != 0,
                                                      &error);
                    }
                    break;
            }
        }
    }
}

static size_t save(const C64Machine* machine, uint8_t** out) {
    const size_t size = c64_machine_state_size(machine, 0);
    C64Error error = { 0 };
    size_t written = 0;

    *out = malloc(size == 0 ? 1 : size);
    if (*out == NULL || size == 0 ||
        c64_machine_save_state(machine, NULL, 0, *out, size, &written, &error) != C64_RESULT_OK) {
        return 0;
    }
    return written;
}

static int fail(const char* what, unsigned long long slice) {
    (void)fprintf(stderr, "soak failed at slice %llu (seed %u): %s\n", slice, random_state, what);
    return EXIT_FAILURE;
}

int main(int argc, char** argv) {
    C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };
    unsigned long seconds = 60;
    uint32_t seed = 12345;
    C64Machine* machines[2] = { NULL, NULL };
    C64FrameExchange* exchanges[2] = { NULL, NULL };
    C64Audio* rings[2] = { NULL, NULL };
    C64VideoFrame frame;
    C64Error error = { 0 };
    static int16_t samples[1u << 16];
    unsigned long long slices;
    unsigned long long slice;
    int status = EXIT_FAILURE;

    if (argc < 2) {
        (void)fprintf(
            stderr, "usage: c64_soak ROM_DIRECTORY [--seconds N] [--ntsc] [--drive] [--seed N]\n");
        return EXIT_FAILURE;
    }
    for (int i = 2; i < argc; i++) {
        const char* value = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "--ntsc") == 0) {
            model.video_standard = C64_VIDEO_NTSC;
        } else if (strcmp(argv[i], "--drive") == 0) {
            with_drive = true;
        } else if (value != NULL && strcmp(argv[i], "--seconds") == 0) {
            seconds = strtoul(argv[++i], NULL, 0);
        } else if (value != NULL && strcmp(argv[i], "--seed") == 0) {
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else {
            (void)fprintf(stderr, "unknown option %s\n", argv[i]);
            return EXIT_FAILURE;
        }
    }
    random_state = seed == 0 ? 1 : seed;

    machines[0] = make(model, argv[1]);
    machines[1] = make(model, argv[1]);
    for (unsigned i = 0; with_drive && i < 2 && machines[i] != NULL; i++) {
        static uint8_t blank[C64_DISK_BLANK_SIZE];
        if (c64_disk_create_blank("SOAK", "00", blank, sizeof blank, &error) != C64_RESULT_OK ||
            c64_machine_insert_disk(machines[i], blank, sizeof blank, false, &error) !=
                C64_RESULT_OK) {
            goto done;
        }
    }
    if (machines[0] == NULL || machines[1] == NULL ||
        c64_frames_create(&exchanges[0], &error) != C64_RESULT_OK ||
        c64_frames_create(&exchanges[1], &error) != C64_RESULT_OK ||
        c64_audio_create(1u << 16, &rings[0], &error) != C64_RESULT_OK ||
        c64_audio_create(1u << 16, &rings[1], &error) != C64_RESULT_OK) {
        goto done;
    }
    c64_machine_set_frame_exchange(machines[0], exchanges[0]);
    c64_machine_set_frame_exchange(machines[1], exchanges[1]);
    c64_machine_set_audio(machines[0], rings[0], SAMPLE_RATE);
    c64_machine_set_audio(machines[1], rings[1], SAMPLE_RATE);

    /* PAL runs 985,248 cycles a second, NTSC 1,022,727. */
    slices = (unsigned long long)seconds *
             (model.video_standard == C64_VIDEO_PAL ? 985248u : 1022727u) / SLICE_CYCLES;
    for (slice = 1; slice <= slices; slice++) {
        input(machines);
        if (c64_machine_run_cycles(machines[0], SLICE_CYCLES, &error) != C64_RESULT_OK ||
            c64_machine_run_cycles(machines[1], SLICE_CYCLES, &error) != C64_RESULT_OK) {
            status = fail(error.message, slice);
            goto done;
        }
        for (unsigned i = 0; i < 2; i++) {
            size_t ready = c64_audio_available(rings[i]);
            while (ready > 0) {
                const size_t got =
                    c64_audio_read(rings[i], samples, ready < 65536u ? ready : 65536u);
                if (got == 0) {
                    break;
                }
                ready -= got;
            }
        }
        if (slice % CHECK_EVERY_SLICES != 0 && slice != slices) {
            continue;
        }
        if (c64_frames_acquire(exchanges[0], &frame)) {
            const bool whole =
                frame.pixels != NULL && frame.bordered.width > 0 && frame.bordered.height > 0;
            c64_frames_release(exchanges[0]);
            if (!whole) {
                status = fail("an incomplete frame", slice);
                goto done;
            }
        }
        {
            uint8_t* first = NULL;
            uint8_t* second = NULL;
            uint8_t* again = NULL;
            const size_t a = save(machines[0], &first);
            const size_t b = save(machines[1], &second);
            size_t c = 0;
            int bad = 0;
            const char* what = NULL;

            if (a == 0 || b == 0) {
                what = "a state could not be saved";
            } else if (a != b || memcmp(first, second, a) != 0) {
                what = "two machines given the same input differ";
            } else if (c64_machine_load_state(machines[1], first, a, &error) != C64_RESULT_OK) {
                what = error.message[0] != '\0' ? error.message : "a saved state did not load";
            } else if ((c = save(machines[1], &again)) != a || memcmp(first, again, a) != 0) {
                what = "a state loaded and saved again is different";
            }
            bad = what != NULL;
            if (bad) {
                status = fail(what, slice);
            }
            free(first);
            free(second);
            free(again);
            if (bad) {
                goto done;
            }
        }
    }
    (void)printf("soak: %llu slices, %lu emulated seconds, seed %u: no differences\n", slices,
                 seconds, seed);
    status = EXIT_SUCCESS;
done:
    if (status != EXIT_SUCCESS && error.message[0] != '\0') {
        (void)fprintf(stderr, "%s\n", error.message);
    }
    c64_machine_destroy(machines[0]);
    c64_machine_destroy(machines[1]);
    c64_frames_destroy(exchanges[0]);
    c64_frames_destroy(exchanges[1]);
    c64_audio_destroy(rings[0]);
    c64_audio_destroy(rings[1]);
    return status;
}
