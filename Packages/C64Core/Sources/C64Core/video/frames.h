#ifndef C64_VIDEO_FRAMES_H
#define C64_VIDEO_FRAMES_H

#include "C64Core.h"

/* The producer's side of the frame exchange declared in C64Core.h. */

/* The buffer to draw the next frame into: C64_FRAME_MAX_BYTES, valid until publish. */
uint8_t* c64_frames_back(C64FrameExchange* frames);
/* Hands the back buffer to the consumer, describing what is in it. Never blocks: a frame the
 * consumer has not taken is overwritten. */
void c64_frames_publish(C64FrameExchange* frames, const C64VideoFrame* layout);

#endif
