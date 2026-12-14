/* One thread publishes frames as fast as it can while another leases them. Every leased frame must
 * be whole (all bytes from the same publication) and newer than or equal to the last one. Build
 * with -fsanitize=thread to have the hand-over's memory ordering checked too. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "video/frames.h"

#define FRAMES 100000u
#define BYTES 4096u

static atomic_bool done;

static void* produce(void* context) {
    C64FrameExchange* frames = context;
    const C64VideoFrame layout = { .width = BYTES / 4, .height = 1, .stride = BYTES };

    for (unsigned i = 1; i <= FRAMES; i++) {
        memset(c64_frames_back(frames), (int)(i & 0xFFu), BYTES);
        c64_frames_publish(frames, &layout);
    }
    atomic_store(&done, true);
    return NULL;
}

int main(void) {
    C64FrameExchange* frames = NULL;
    C64Error error = { 0 };
    C64VideoFrame frame;
    pthread_t producer;
    uint64_t last = 0;
    unsigned long leased = 0;
    bool finished = false;

    if (c64_frames_create(&frames, &error) != C64_RESULT_OK ||
        pthread_create(&producer, NULL, produce, frames) != 0) {
        return EXIT_FAILURE;
    }
    while (!finished) {
        finished = atomic_load(&done); /* one more pass after the producer stops */
        if (!c64_frames_acquire(frames, &frame)) {
            continue;
        }
        const uint8_t expected = (uint8_t)(frame.sequence & 0xFFu);
        for (unsigned i = 0; i < BYTES; i++) {
            if (frame.pixels[i] != expected) {
                (void)fprintf(stderr, "torn frame %llu\n", (unsigned long long)frame.sequence);
                return EXIT_FAILURE;
            }
        }
        if (frame.sequence < last) {
            (void)fprintf(stderr, "frames went backwards\n");
            return EXIT_FAILURE;
        }
        last = frame.sequence;
        leased++;
        c64_frames_release(frames);
    }
    (void)pthread_join(producer, NULL);
    c64_frames_destroy(frames);
    (void)printf("%lu leases of %u frames, last %llu\n", leased, FRAMES, (unsigned long long)last);
    return last == FRAMES ? EXIT_SUCCESS : EXIT_FAILURE;
}
