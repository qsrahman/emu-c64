#ifndef C64_AUDIO_RING_H
#define C64_AUDIO_RING_H

#include "C64Core.h"

/* The producer's side of the sample ring declared in C64Core.h. */

/* Appends one sample. A full ring drops it and counts an overrun. Never blocks. */
void c64_audio_write(C64Audio* audio, int16_t sample);

#endif
