/* Runs one program from the VICE test suite: boots the user's firmware, loads the PRG, types RUN
 * and waits for the program to report through $D7FF. testbench.py drives it over the suite.
 *
 * usage: c64_testbench ROM_DIRECTORY PRG CYCLES [--ntsc] [--8580] [--drive] [--disk D64] [--bmp FILE]
 * --disk implies --drive. The image is only read.
 *
 * Exit status: 0 the program reported success, 1 failure, 2 nothing was reported in CYCLES,
 * 3 the run could not be set up. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "machine/machine.h"
#include "prg.h"
#include "roms.h"

#define BOOT_CYCLES 3000000u
#define SLICE 1000u

static int insert_disk(C64Machine* machine, const char* path) {
    static uint8_t image[1u << 20];
    C64Error error = { 0 };
    FILE* file = fopen(path, "rb");
    size_t length;

    if (file == NULL) {
        (void)fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    length = fread(image, 1, sizeof image, file);
    (void)fclose(file);
    if (c64_machine_insert_disk(machine, image, length, false, &error) != C64_RESULT_OK) {
        (void)fprintf(stderr, "%s: %s\n", path, error.message);
        return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };
    const char* bmp = NULL;
    const char* disk = NULL;
    bool drive = false;
    C64Machine* machine = NULL;
    C64FrameExchange* frames = NULL;
    C64Error error = { 0 };
    unsigned long limit;
    int code = -1;
    int status = 3;

    if (argc < 4) {
        (void)fprintf(stderr, "usage: c64_testbench ROM_DIRECTORY PRG CYCLES [options]\n");
        return 3;
    }
    limit = strtoul(argv[3], NULL, 0);
    for (int i = 4; i < argc; i++) {
        if (strcmp(argv[i], "--ntsc") == 0) {
            model.video_standard = C64_VIDEO_NTSC;
        } else if (strcmp(argv[i], "--8580") == 0) {
            model.sid_model = C64_SID_8580;
        } else if (strcmp(argv[i], "--drive") == 0) {
            drive = true;
        } else if (strcmp(argv[i], "--disk") == 0 && i + 1 < argc) {
            disk = argv[++i];
            drive = true;
        } else if (strcmp(argv[i], "--bmp") == 0 && i + 1 < argc) {
            bmp = argv[++i];
        }
    }
    if (c64_machine_create(&model, &machine, &error) == C64_RESULT_OK &&
        c64_frames_create(&frames, &error) == C64_RESULT_OK && load_roms(machine, argv[1]) &&
        (!drive || load_drive(machine, argv[1])) && (disk == NULL || insert_disk(machine, disk)) &&
        c64_machine_power_on(machine, &error) == C64_RESULT_OK) {
        c64_machine_set_frame_exchange(machine, frames);
        (void)c64_machine_run_cycles(machine, BOOT_CYCLES, &error);
        if (run_prg(machine, argv[2])) {
            for (unsigned long done = 0; done < limit && code < 0; done += SLICE) {
                (void)c64_machine_run_cycles(machine, SLICE, &error);
                code = c64_machine_debug_exit(machine);
            }
            status = code < 0 ? 2 : code == 0 ? 0 : 1;
            if (bmp != NULL) {
                /* A frame drawn after the program's last change. */
                C64VideoFrame frame;
                (void)c64_machine_run_cycles(machine, 40000, &error);
                if (c64_frames_acquire(frames, &frame)) {
                    (void)write_bmp(bmp, &frame);
                    c64_frames_release(frames);
                }
            }
        }
    }
    c64_machine_destroy(machine);
    c64_frames_destroy(frames);
    return status;
}
