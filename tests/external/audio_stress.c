/* One thread writes a counting sequence while another reads it. Every sample read must be the next
 * in order: none torn, repeated or stale. Build with -fsanitize=thread to check the ordering. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#include "audio/ring.h"

#define SAMPLES 2000000u
#define BLOCK 256u

static void* produce(void* context) {
    C64Audio* audio = context;
    for (unsigned i = 0; i < SAMPLES;) {
        /* Wait for room, so that nothing is dropped and the sequence can be checked. */
        if (c64_audio_available(audio) < 1024u) {
            c64_audio_write(audio, (int16_t)(i & 0x7FFFu));
            i++;
        }
    }
    return NULL;
}

int main(void) {
    C64Audio* audio = NULL;
    C64Error error = { 0 };
    int16_t block[BLOCK];
    pthread_t producer;
    unsigned expected = 0;

    if (c64_audio_create(1024, &audio, &error) != C64_RESULT_OK ||
        pthread_create(&producer, NULL, produce, audio) != 0) {
        return EXIT_FAILURE;
    }
    while (expected < SAMPLES) {
        const size_t taken = c64_audio_read(audio, block, BLOCK);
        for (size_t i = 0; i < taken; i++, expected++) {
            if (block[i] != (int16_t)(expected & 0x7FFFu)) {
                (void)fprintf(stderr, "wrong sample at %u\n", expected);
                return EXIT_FAILURE;
            }
        }
    }
    (void)pthread_join(producer, NULL);
    (void)printf("%u samples in order, %llu overruns\n", expected,
                 (unsigned long long)c64_audio_stats(audio).overruns);
    c64_audio_destroy(audio);
    return EXIT_SUCCESS;
}
