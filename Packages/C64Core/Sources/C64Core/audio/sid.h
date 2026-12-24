#ifndef C64_AUDIO_SID_H
#define C64_AUDIO_SID_H

#include <stdbool.h>
#include <stdint.h>

#include "c64_types.h"
#include "core/state_io.h"

/* The 6581/8580 SID, run one CPU cycle at a time, written from the published descriptions of its
 * behavior. It is a digital approximation: see docs/timing.md for what is not modelled. */

typedef enum C64SidEnvelope {
    C64_ENV_ATTACK,
    C64_ENV_DECAY_SUSTAIN,
    C64_ENV_RELEASE
} C64SidEnvelope;

typedef struct C64SidVoice {
    uint32_t phase;      /* 24 bits */
    uint32_t wave_phase; /* the accumulator a cycle ago */
    uint32_t noise;      /* 23-bit shift register */
    uint32_t noise_fade; /* cycles of test left until the register has filled with ones */
    C64Byte shift_wait;  /* cycles until the noise register shifts */
    bool msb_rose;       /* the accumulator's top bit went 0 to 1 this cycle */
    uint16_t held;       /* 12 bits: the output while no waveform is selected */
    uint32_t fade;       /* cycles until that drains to zero */
    uint16_t frequency;
    uint16_t pulse_width; /* 12 bits */
    C64Byte control;
    C64Byte attack_decay;
    C64Byte sustain_release;

    C64SidEnvelope state;
    C64Byte level;       /* the envelope, 0 to 255 */
    uint16_t rate_count; /* 15 bits */
    C64Byte exp_count;   /* slows the fall as the level drops */
    C64Byte exp_period;
    bool hold_zero; /* reached zero: stays until the next attack */
    /* The envelope logic lags: these count the cycles left until a gate write acts and until a
     * step that the rate counter has asked for lands. */
    C64Byte gate_wait;
    C64Byte step_wait;
    C64Byte level_read; /* what $D41C reads: the level a cycle ago */
} C64SidVoice;

typedef struct C64Sid {
    C64SidVoice voices[3];
    uint16_t cutoff; /* 11 bits */
    C64Byte routing; /* $D417: resonance and which voices are filtered */
    C64Byte mode;    /* $D418: filter type, voice 3 off and volume */
    C64Byte bus;     /* the last value written: what write-only registers read as */
    unsigned muted;  /* voice bits silenced by the host, not by the program */

    bool is_8580;
    uint32_t clock_hz;

    /* Filter state and coefficients. */
    float low, band;
    float cutoff_step;
    float damping;

    /* Sample generation: a low-pass at chip rate, then one sample every clock/rate cycles. */
    uint32_t sample_rate; /* 0 produces nothing */
    uint64_t sample_phase;
    float smooth1, smooth2;
    float smoothing;
    float blocker_input, blocker_output; /* removes the constant offset, as the board does */
} C64Sid;

void c64_sid_init(C64Sid* sid, bool is_8580, uint32_t clock_hz);
/* The reset line. The oscillators keep counting from where they were. */
void c64_sid_reset(C64Sid* sid);
/* A reset with the oscillators at their power-on value. */
void c64_sid_power_on(C64Sid* sid);
/* 0 stops sample generation. Changing the rate keeps the filter state. */
void c64_sid_set_sample_rate(C64Sid* sid, uint32_t sample_rate);

/* One CPU cycle. Returns true and stores a sample when one is due. */
bool c64_sid_tick(C64Sid* sid, int16_t* sample);

/* reg is mirrored every 32 bytes. Reading has no side effects; a read by the CPU is reported
 * separately, as what a readable register drives onto the bus stays there. */
C64Byte c64_sid_read(const C64Sid* sid, unsigned reg);
void c64_sid_note_read(C64Sid* sid, unsigned reg, C64Byte value);
void c64_sid_write(C64Sid* sid, unsigned reg, C64Byte value);

/* Version 2 added what lags in the envelope and the held waveform output, version 3 the noise
 * register's fade under the test bit. */
#define C64_SID_STATE_VERSION 3u

/* Save states. What the host chooses (sample rate, muted voices) and the model (6581 or 8580,
 * clock) are not state. The load fills *sid, which must be a copy of the live chip, and returns
 * false if the bytes are not a state this chip can be in. Floats are saved as their IEEE 754 bits;
 * a state is exact only between builds that compute them the same way. */
void c64_sid_save_state(const C64Sid* sid, C64StateWriter* writer);
bool c64_sid_load_state(C64Sid* sid, C64StateReader* reader, uint16_t version);

#endif
