/* A single-producer, single-consumer ring of samples. The indices only ever grow; each is written
 * by one side and read by the other, so release and acquire ordering is all that is needed. */
#include "audio/ring.h"

#include <stdatomic.h>
#include <stdlib.h>

#include "core/error.h"

struct C64Audio {
    size_t capacity;          /* a power of two */
    atomic_size_t written;    /* producer */
    atomic_size_t consumed;   /* consumer */
    atomic_size_t discard_to; /* producer: skip everything before this */
    atomic_uint_fast64_t underruns;
    atomic_uint_fast64_t overruns;
    int16_t samples[];
};

C64Result c64_audio_create(size_t capacity, C64Audio** out, C64Error* error) {
    C64Audio* audio;

    if (out == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no audio pointer");
    }
    *out = NULL;
    if (capacity == 0 || (capacity & (capacity - 1)) != 0 || capacity > (1u << 24)) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                             "the audio capacity must be a power of two");
    }
    audio = calloc(1, sizeof *audio + capacity * sizeof audio->samples[0]);
    if (audio == NULL) {
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate audio buffer");
    }
    audio->capacity = capacity;
    atomic_init(&audio->written, 0);
    atomic_init(&audio->consumed, 0);
    atomic_init(&audio->discard_to, 0);
    atomic_init(&audio->underruns, 0);
    atomic_init(&audio->overruns, 0);
    *out = audio;
    return C64_RESULT_OK;
}

void c64_audio_destroy(C64Audio* audio) {
    free(audio);
}

void c64_audio_write(C64Audio* audio, int16_t sample) {
    const size_t written = atomic_load_explicit(&audio->written, memory_order_relaxed);
    /* Acquire: the consumer is done with a slot before it is written again. */
    const size_t consumed = atomic_load_explicit(&audio->consumed, memory_order_acquire);

    if (written - consumed >= audio->capacity) {
        (void)atomic_fetch_add_explicit(&audio->overruns, 1, memory_order_relaxed);
        return;
    }
    audio->samples[written & (audio->capacity - 1)] = sample;
    atomic_store_explicit(&audio->written, written + 1, memory_order_release);
}

void c64_audio_write_silence(C64Audio* audio, size_t count) {
    for (size_t i = 0; audio != NULL && i < count; i++) {
        c64_audio_write(audio, 0);
    }
}

void c64_audio_flush(C64Audio* audio) {
    if (audio != NULL) {
        atomic_store_explicit(&audio->discard_to,
                              atomic_load_explicit(&audio->written, memory_order_relaxed),
                              memory_order_release);
    }
}

size_t c64_audio_read(C64Audio* audio, int16_t* destination, size_t count) {
    size_t consumed;
    size_t written;
    size_t discard;
    size_t taken;

    if (audio == NULL || destination == NULL) {
        return 0;
    }
    consumed = atomic_load_explicit(&audio->consumed, memory_order_relaxed);
    /* discard_to is read first: it never passes the written count read after it. */
    discard = atomic_load_explicit(&audio->discard_to, memory_order_acquire);
    written = atomic_load_explicit(&audio->written, memory_order_acquire);
    if (discard > consumed) {
        consumed = discard;
    }
    taken = written - consumed < count ? written - consumed : count;
    for (size_t i = 0; i < taken; i++) {
        destination[i] = audio->samples[(consumed + i) & (audio->capacity - 1)];
    }
    for (size_t i = taken; i < count; i++) {
        destination[i] = 0;
    }
    if (taken < count) {
        (void)atomic_fetch_add_explicit(&audio->underruns, 1, memory_order_relaxed);
    }
    atomic_store_explicit(&audio->consumed, consumed + taken, memory_order_release);
    return taken;
}

size_t c64_audio_available(const C64Audio* audio) {
    if (audio == NULL) {
        return 0;
    }
    const size_t consumed = atomic_load_explicit(&audio->consumed, memory_order_acquire);
    const size_t written = atomic_load_explicit(&audio->written, memory_order_acquire);
    const size_t discard = atomic_load_explicit(&audio->discard_to, memory_order_acquire);
    const size_t start = discard > consumed ? discard : consumed;
    return written > start ? written - start : 0;
}

C64AudioStats c64_audio_stats(const C64Audio* audio) {
    C64AudioStats stats = { 0, 0 };

    if (audio != NULL) {
        stats.underruns = atomic_load_explicit(&audio->underruns, memory_order_relaxed);
        stats.overruns = atomic_load_explicit(&audio->overruns, memory_order_relaxed);
    }
    return stats;
}
