/* A single-producer, single-consumer triple buffer. Three slots rotate between the producer
 * (back), the consumer (front) and the hand-over point (middle). Each side only ever touches its
 * own slot, and they trade slots by atomically exchanging the middle index. */
#include "video/frames.h"

#include <stdatomic.h>
#include <stdlib.h>

#include "core/error.h"

#define SLOT_MASK 3u
#define FRESH 4u /* the middle slot holds a frame the consumer has not seen */

typedef struct Slot {
    C64VideoFrame frame;
    uint8_t pixels[C64_FRAME_MAX_BYTES];
} Slot;

struct C64FrameExchange {
    Slot slots[3];
    atomic_uint middle;
    unsigned back;  /* producer only */
    unsigned front; /* consumer only */
    uint64_t sequence;
    bool leased;    /* consumer only */
    bool published; /* consumer only: front holds a frame */
};

C64Result c64_frames_create(C64FrameExchange** out, C64Error* error) {
    C64FrameExchange* frames;

    if (out == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no exchange pointer");
    }
    *out = NULL;
    frames = calloc(1, sizeof *frames);
    if (frames == NULL) {
        return c64_error_set(error, C64_RESULT_OUT_OF_MEMORY, "could not allocate frame buffers");
    }
    frames->back = 0;
    frames->front = 2;
    atomic_init(&frames->middle, 1u);
    *out = frames;
    return C64_RESULT_OK;
}

void c64_frames_destroy(C64FrameExchange* frames) {
    free(frames);
}

uint8_t* c64_frames_back(C64FrameExchange* frames) {
    return frames->slots[frames->back].pixels;
}

void c64_frames_publish(C64FrameExchange* frames, const C64VideoFrame* layout) {
    Slot* slot = &frames->slots[frames->back];
    unsigned previous;

    slot->frame = *layout;
    slot->frame.pixels = slot->pixels;
    slot->frame.sequence = ++frames->sequence;
    /* Release: the consumer that takes this slot must see the pixels written above. Acquire: the
     * slot coming back may have been read by the consumer until now. */
    previous =
        atomic_exchange_explicit(&frames->middle, frames->back | FRESH, memory_order_acq_rel);
    frames->back = previous & SLOT_MASK;
}

bool c64_frames_acquire(C64FrameExchange* frames, C64VideoFrame* out) {
    if (frames == NULL || out == NULL || frames->leased) {
        return false;
    }
    if (atomic_load_explicit(&frames->middle, memory_order_relaxed) & FRESH) {
        const unsigned previous =
            atomic_exchange_explicit(&frames->middle, frames->front, memory_order_acq_rel);
        frames->front = previous & SLOT_MASK;
        frames->published = true;
    }
    if (!frames->published) {
        return false;
    }
    *out = frames->slots[frames->front].frame;
    frames->leased = true;
    return true;
}

void c64_frames_release(C64FrameExchange* frames) {
    if (frames != NULL) {
        frames->leased = false;
    }
}
