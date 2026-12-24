#include "audio/sid.h"

#include <math.h>
#include <string.h>

enum {
    CTRL_GATE = 0x01,
    CTRL_SYNC = 0x02,
    CTRL_RING = 0x04,
    CTRL_TEST = 0x08,
    CTRL_TRIANGLE = 0x10,
    CTRL_SAWTOOTH = 0x20,
    CTRL_PULSE = 0x40,
    CTRL_NOISE = 0x80
};

enum { MODE_LOW = 0x10, MODE_BAND = 0x20, MODE_HIGH = 0x40, MODE_VOICE3_OFF = 0x80 };

#define PHASE_MASK 0xFFFFFFu
/* The noise register after the reset line: all ones, then the shift that letting go makes. */
#define NOISE_RESET 0x7FFFFEu
#define NOISE_MASK 0x7FFFFFu
#define SHIFT_WAIT 2u
/* Roughly how long the test bit must be held before the noise register has filled with ones: from
 * published measurements, and it varies with the chip and its temperature. */
#define NOISE_FADE_6581 35000u
#define NOISE_FADE_8580 2500000u
#define PHASE_POWER_ON 0x555555u
/* Cycles from a gate write to the envelope acting on it. An attack selects the decay rate for the
 * cycle before it starts, and a release waits longer while a step is on its way. */
#define ATTACK_WAIT 3u
#define RELEASE_WAIT 2u
/* Cycles from a rate match to the step; one more for a step the exponential counter let through. */
#define STEP_WAIT 2u
/* Roughly how long the output of a voice with no waveform takes to drain: it varies with the chip
 * and its temperature, and is far longer on the 8580. */
#define FADE_6581 100000u
#define FADE_8580 1000000u
#define PI 3.14159265358979323846f

/* Cycles between envelope steps for each of the sixteen rates. */
static const uint16_t rate_periods[16] = { 9,   32,  63,   95,   149,  220,   267,   313,
                                           392, 977, 1954, 3126, 3907, 11720, 19532, 31251 };

/* The fall from the peak is piecewise exponential: each step takes this many rate periods. */
static void update_exp_period(C64SidVoice* voice) {
    switch (voice->level) {
        case 0xFF:
            voice->exp_period = 1;
            break;
        case 0x5D:
            voice->exp_period = 2;
            break;
        case 0x36:
            voice->exp_period = 4;
            break;
        case 0x1A:
            voice->exp_period = 8;
            break;
        case 0x0E:
            voice->exp_period = 16;
            break;
        case 0x06:
            voice->exp_period = 30;
            break;
        case 0x00:
            voice->exp_period = 1;
            voice->hold_zero = true;
            break;
        default:
            break;
    }
}

static void envelope_step(C64SidVoice* voice) {
    if (voice->hold_zero) {
        return;
    }
    if (voice->state == C64_ENV_ATTACK) {
        if (++voice->level == 0xFF) {
            voice->state = C64_ENV_DECAY_SUSTAIN;
        }
    } else if (voice->state == C64_ENV_RELEASE ||
               voice->level != (voice->sustain_release >> 4) * 0x11u) {
        voice->level--;
    }
    update_exp_period(voice);
}

static void envelope_tick(C64SidVoice* voice) {
    unsigned rate;

    voice->level_read = voice->level;
    if (voice->fade != 0 && --voice->fade == 0) {
        voice->held = 0;
    }
    if (voice->gate_wait != 0) {
        voice->gate_wait--;
        if (!(voice->control & CTRL_GATE)) {
            if (voice->gate_wait == 0) {
                voice->state = C64_ENV_RELEASE;
            }
        } else if (voice->gate_wait == 1) {
            voice->state = C64_ENV_DECAY_SUSTAIN;
        } else if (voice->gate_wait == 0) {
            voice->state = C64_ENV_ATTACK;
            voice->hold_zero = false;
        }
    }
    if (voice->step_wait != 0 && --voice->step_wait == 0) {
        envelope_step(voice);
    }

    switch (voice->state) {
        case C64_ENV_ATTACK:
            rate = voice->attack_decay >> 4;
            break;
        case C64_ENV_DECAY_SUSTAIN:
            rate = voice->attack_decay & 0x0Fu;
            break;
        default:
            rate = voice->sustain_release & 0x0Fu;
            break;
    }
    /* The counter is only compared for equality. Lowering the rate below its current value makes
     * it run all the way round first: the chip's well-known envelope delay. */
    /* On the chip it is a shift register with 32767 states, so it wraps a cycle short of 2^15. */
    voice->rate_count = (uint16_t)(voice->rate_count == 0x7FFFu ? 1u : voice->rate_count + 1u);
    if (voice->rate_count != rate_periods[rate]) {
        return;
    }
    voice->rate_count = 0;
    if (voice->state != C64_ENV_ATTACK && ++voice->exp_count < voice->exp_period) {
        return;
    }
    voice->step_wait =
        (C64Byte)(STEP_WAIT + (voice->state != C64_ENV_ATTACK && voice->exp_period > 1 ? 1u : 0u));
    voice->exp_count = 0;
}

static void oscillator_tick(C64SidVoice* voice) {
    const uint32_t previous = voice->phase;

    voice->msb_rose = false;
    voice->wave_phase = previous;
    if (voice->control & CTRL_TEST) {
        voice->phase = 0;
        voice->shift_wait = 0; /* the release makes the shift */
        if (voice->noise_fade != 0 && --voice->noise_fade == 0) {
            voice->noise = NOISE_MASK;
        }
        return;
    }
    if (voice->shift_wait != 0 && --voice->shift_wait == 0) {
        const uint32_t bit = ((voice->noise >> 22) ^ (voice->noise >> 17)) & 1u;
        voice->noise = ((voice->noise << 1) | bit) & NOISE_MASK;
    }
    voice->phase = (previous + voice->frequency) & PHASE_MASK;
    voice->msb_rose = !(previous & 0x800000u) && (voice->phase & 0x800000u);
    /* The noise register shifts two cycles after accumulator bit 19 rises. */
    if (!(previous & 0x080000u) && (voice->phase & 0x080000u)) {
        voice->shift_wait = SHIFT_WAIT;
    }
}

/* The register bits that drive the noise waveform's bits 11 down to 4. */
static const uint8_t noise_taps[8] = { 20, 18, 14, 11, 9, 5, 2, 0 };

/* The voice's 12-bit waveform. source is the voice that syncs and ring-modulates this one. */
static unsigned waveform(const C64Sid* sid, unsigned v) {
    const C64SidVoice* voice = &sid->voices[v];
    const C64SidVoice* source = &sid->voices[(v + 2) % 3];
    /* On the 8580 the accumulator reaches the sawtooth and triangle a cycle late. */
    const uint32_t phase = sid->is_8580 ? voice->wave_phase : voice->phase;
    unsigned output = 0xFFF;

    if ((voice->control & (CTRL_TRIANGLE | CTRL_SAWTOOTH | CTRL_PULSE | CTRL_NOISE)) == 0) {
        return voice->held; /* nothing selected: the output stays where it was */
    }
    /* Selecting several waveforms roughly ANDs them; the real chip is analog and messier. */
    if (voice->control & CTRL_TRIANGLE) {
        /* The top bit folds the ramp back down; ring modulation flips it with the source's. */
        const uint32_t top = (voice->control & CTRL_RING) ? phase ^ ~source->phase : phase;
        const uint32_t folded = (top & 0x800000u) ? ~phase : phase;
        output &= (folded >> 11) & 0xFFFu;
    }
    if (voice->control & CTRL_SAWTOOTH) {
        output &= phase >> 12;
    }
    if (voice->control & CTRL_PULSE) {
        const bool high =
            (voice->control & CTRL_TEST) || (voice->phase >> 12) >= voice->pulse_width;
        output &= high ? 0xFFFu : 0u;
    }
    if (voice->control & CTRL_NOISE) {
        unsigned byte = 0;

        for (unsigned i = 0; i < 8; i++) {
            byte = (byte << 1) | ((voice->noise >> noise_taps[i]) & 1u);
        }
        output &= byte << 4;
    }
    return output;
}

/* Noise selected with another waveform: an output bit the other pulls low also clears the register
 * bit that drives it, so the noise wears away. */
static void noise_writeback(C64Sid* sid, unsigned v) {
    C64SidVoice* voice = &sid->voices[v];

    if ((voice->control & CTRL_NOISE) == 0 ||
        (voice->control & (CTRL_TRIANGLE | CTRL_SAWTOOTH | CTRL_PULSE)) == 0) {
        return;
    }
    const unsigned output = waveform(sid, v);

    for (unsigned i = 0; i < 8; i++) {
        if ((output & (0x800u >> i)) == 0) {
            voice->noise &= ~(1u << noise_taps[i]);
        }
    }
}

/* Letting go of the test bit shifts the noise register once. Whether the waveform selected until
 * now still writes back into it first depends on what replaces it: the rule fitted to the chip
 * readings in VICE's wb_testsuite. */
static void release_test(C64Sid* sid, unsigned v, C64Byte value) {
    C64SidVoice* voice = &sid->voices[v];
    const unsigned old = voice->control >> 4;
    const unsigned next = value >> 4;
    const bool writes_back =
        sid->is_8580 && (old & 2u) ? (next & 3u) != 0 : (old & next & 3u) != 0 || (old & 7u) == 4u;

    if (writes_back && (next & 8u)) {
        noise_writeback(sid, v);
    }
    voice->noise = ((voice->noise << 1) | ((~voice->noise >> 17) & 1u)) & NOISE_MASK;
}

/* The cutoff frequency for the 11-bit register. The 8580 is close to linear. The 6581 barely
 * moves at the low end and rises steeply in the middle; its real curve differs chip to chip. */
static float cutoff_hz(const C64Sid* sid) {
    const float x = (float)sid->cutoff / 2047.0f;

    if (sid->is_8580) {
        return 30.0f + x * 12000.0f;
    }
    return 220.0f + 17000.0f / (1.0f + expf(-9.0f * (x - 0.6f)));
}

static void update_filter(C64Sid* sid) {
    const float resonance = (float)(sid->routing >> 4) / 15.0f;

    sid->cutoff_step = 2.0f * sinf(PI * cutoff_hz(sid) / (float)sid->clock_hz);
    sid->damping = 1.0f / (0.7f + resonance * (sid->is_8580 ? 5.0f : 2.0f));
}

void c64_sid_init(C64Sid* sid, bool is_8580, uint32_t clock_hz) {
    memset(sid, 0, sizeof *sid);
    sid->is_8580 = is_8580;
    sid->clock_hz = clock_hz;
    c64_sid_power_on(sid);
}

void c64_sid_reset(C64Sid* sid) {
    const bool is_8580 = sid->is_8580;
    const uint32_t clock_hz = sid->clock_hz;
    const uint32_t sample_rate = sid->sample_rate;
    const unsigned muted = sid->muted;
    const uint32_t phase[3] = { sid->voices[0].phase, sid->voices[1].phase, sid->voices[2].phase };

    memset(sid, 0, sizeof *sid);
    sid->is_8580 = is_8580;
    sid->clock_hz = clock_hz;
    sid->muted = muted;
    for (unsigned i = 0; i < 3; i++) {
        sid->voices[i].phase = phase[i];
        sid->voices[i].noise = NOISE_RESET;
        sid->voices[i].state = C64_ENV_RELEASE;
        sid->voices[i].hold_zero = true;
        sid->voices[i].exp_period = 1;
    }
    update_filter(sid);
    c64_sid_set_sample_rate(sid, sample_rate);
}

void c64_sid_power_on(C64Sid* sid) {
    for (unsigned i = 0; i < 3; i++) {
        sid->voices[i].phase = PHASE_POWER_ON;
    }
    c64_sid_reset(sid);
}

void c64_sid_set_sample_rate(C64Sid* sid, uint32_t sample_rate) {
    sid->sample_rate = sample_rate;
    if (sample_rate != 0) {
        /* Two one-pole stages near the top of hearing limit what folds back when sampling. */
        const float corner = 0.45f * (float)sample_rate;
        sid->smoothing = 1.0f - expf(-2.0f * PI * corner / (float)sid->clock_hz);
    }
}

/* The three voices mixed through the filter: about -1 to 1 at full volume. */
static float mix(C64Sid* sid) {
    /* The 6581's voices sit on a constant offset, which is why writing the volume register is
     * audible and can play samples. The 8580 has almost none. */
    const float offset = sid->is_8580 ? 0.02f : 0.35f;
    float direct = 0.0f;
    float filtered = 0.0f;
    float out;

    for (unsigned i = 0; i < 3; i++) {
        const C64SidVoice* voice = &sid->voices[i];
        float value = 0.0f;

        if ((sid->muted & (1u << i)) == 0) {
            const int wave = (int)waveform(sid, i) - 0x800;
            value = (float)wave * (float)voice->level / (2048.0f * 255.0f);
        }
        value += offset;
        if (sid->routing & (1u << i)) {
            filtered += value;
        } else if (i != 2 || (sid->mode & MODE_VOICE3_OFF) == 0) {
            direct += value;
        }
    }

    /* A state-variable filter, stable at these step sizes. */
    sid->low += sid->cutoff_step * sid->band;
    const float high = filtered - sid->low - sid->damping * sid->band;
    sid->band += sid->cutoff_step * high;

    out = direct;
    if (sid->mode & MODE_LOW) {
        out += sid->low;
    }
    if (sid->mode & MODE_BAND) {
        out += sid->band;
    }
    if (sid->mode & MODE_HIGH) {
        out += high;
    }
    return out * (float)(sid->mode & 0x0Fu) / (15.0f * 3.0f);
}

bool c64_sid_tick(C64Sid* sid, int16_t* sample) {
    for (unsigned i = 0; i < 3; i++) {
        oscillator_tick(&sid->voices[i]);
        envelope_tick(&sid->voices[i]);
    }
    /* Hard sync happens after every oscillator has moved, so the order does not matter. */
    for (unsigned i = 0; i < 3; i++) {
        if ((sid->voices[i].control & CTRL_SYNC) && sid->voices[(i + 2) % 3].msb_rose) {
            sid->voices[i].phase = 0;
        }
    }
    /* While the test bit is held the register is being reloaded and keeps what it had. */
    for (unsigned i = 0; i < 3; i++) {
        if (!(sid->voices[i].control & CTRL_TEST)) {
            noise_writeback(sid, i);
        }
    }
    const float output = mix(sid);

    if (sid->sample_rate == 0) {
        return false;
    }
    sid->smooth1 += sid->smoothing * (output - sid->smooth1);
    sid->smooth2 += sid->smoothing * (sid->smooth1 - sid->smooth2);
    sid->sample_phase += sid->sample_rate;
    if (sid->sample_phase < sid->clock_hz) {
        return false;
    }
    sid->sample_phase -= sid->clock_hz;

    /* A first-order high-pass at a few hertz. */
    sid->blocker_output = sid->smooth2 - sid->blocker_input + 0.999f * sid->blocker_output;
    sid->blocker_input = sid->smooth2;
    float scaled = sid->blocker_output * 24000.0f;
    if (!(scaled <= 32767.0f)) { /* also catches NaN, which cannot be converted */
        scaled = 32767.0f;
    } else if (scaled < -32768.0f) {
        scaled = -32768.0f;
    }
    *sample = (int16_t)scaled;
    return true;
}

C64Byte c64_sid_read(const C64Sid* sid, unsigned reg) {
    switch (reg & 0x1Fu) {
        case 0x19:
        case 0x1A:
            return 0xFF; /* no paddles */
        case 0x1B:
            return (C64Byte)(waveform(sid, 2) >> 4);
        case 0x1C:
            return sid->voices[2].level_read;
        default:
            return sid->bus;
    }
}

void c64_sid_note_read(C64Sid* sid, unsigned reg, C64Byte value) {
    reg &= 0x1Fu;
    if (reg >= 0x19 && reg <= 0x1C) {
        sid->bus = value;
    }
}

static void write_voice(C64Sid* sid, unsigned v, unsigned reg, C64Byte value) {
    C64SidVoice* voice = &sid->voices[v];

    switch (reg) {
        case 0:
            voice->frequency = (uint16_t)((voice->frequency & 0xFF00u) | value);
            break;
        case 1:
            voice->frequency = (uint16_t)((voice->frequency & 0x00FFu) | ((unsigned)value << 8));
            break;
        case 2:
            voice->pulse_width = (uint16_t)((voice->pulse_width & 0x0F00u) | value);
            break;
        case 3:
            voice->pulse_width =
                (uint16_t)((voice->pulse_width & 0x00FFu) | ((value & 0x0Fu) << 8));
            break;
        case 4:
            if ((value & CTRL_GATE) && !(voice->control & CTRL_GATE)) {
                voice->gate_wait = ATTACK_WAIT;
            } else if (!(value & CTRL_GATE) && (voice->control & CTRL_GATE)) {
                voice->gate_wait = (C64Byte)(RELEASE_WAIT + (voice->step_wait != 0 ? 1u : 0u));
            }
            if ((value & CTRL_TEST) && !(voice->control & CTRL_TEST)) {
                voice->noise_fade = sid->is_8580 ? NOISE_FADE_8580 : NOISE_FADE_6581;
            } else if (!(value & CTRL_TEST) && (voice->control & CTRL_TEST)) {
                release_test(sid, v, value);
            }
            voice->control = value;
            break;
        case 5:
            voice->attack_decay = value;
            break;
        default:
            voice->sustain_release = value;
            break;
    }
}

void c64_sid_write(C64Sid* sid, unsigned reg, C64Byte value) {
    reg &= 0x1Fu;
    sid->bus = value;
    if (reg < 21 && reg % 7 == 4 && (value & 0xF0u) == 0) {
        C64SidVoice* voice = &sid->voices[reg / 7];
        if (voice->control & 0xF0u) {
            voice->held = (uint16_t)waveform(sid, reg / 7);
            voice->fade = sid->is_8580 ? FADE_8580 : FADE_6581;
        }
    }
    if (reg < 21) {
        write_voice(sid, reg / 7, reg % 7, value);
        return;
    }
    switch (reg) {
        case 0x15:
            sid->cutoff = (uint16_t)((sid->cutoff & 0x7F8u) | (value & 0x07u));
            update_filter(sid);
            break;
        case 0x16:
            sid->cutoff = (uint16_t)((sid->cutoff & 0x007u) | ((unsigned)value << 3));
            update_filter(sid);
            break;
        case 0x17:
            sid->routing = value;
            update_filter(sid);
            break;
        case 0x18:
            sid->mode = value;
            break;
        default:
            break;
    }
}

/* ---- save states ---- */

/* Far beyond any level the filter reaches with its coefficients, and small enough that a state
 * with the largest allowed values still cannot overflow in the next samples. */
#define FILTER_STATE_LIMIT 1000.0f

void c64_sid_save_state(const C64Sid* sid, C64StateWriter* writer) {
    for (unsigned i = 0; i < 3; i++) {
        const C64SidVoice* voice = &sid->voices[i];

        c64_state_put_u32(writer, voice->phase);
        c64_state_put_u32(writer, voice->noise);
        c64_state_put_bool(writer, voice->msb_rose);
        c64_state_put_u16(writer, voice->frequency);
        c64_state_put_u16(writer, voice->pulse_width);
        c64_state_put_u8(writer, voice->control);
        c64_state_put_u8(writer, voice->attack_decay);
        c64_state_put_u8(writer, voice->sustain_release);
        c64_state_put_u8(writer, (uint8_t)voice->state);
        c64_state_put_u8(writer, voice->level);
        c64_state_put_u16(writer, voice->rate_count);
        c64_state_put_u8(writer, voice->exp_count);
        c64_state_put_u8(writer, voice->exp_period);
        c64_state_put_bool(writer, voice->hold_zero);
    }
    c64_state_put_u16(writer, sid->cutoff);
    c64_state_put_u8(writer, sid->routing);
    c64_state_put_u8(writer, sid->mode);
    c64_state_put_u8(writer, sid->bus);
    c64_state_put_f32(writer, sid->low);
    c64_state_put_f32(writer, sid->band);
    c64_state_put_u64(writer, sid->sample_phase);
    c64_state_put_f32(writer, sid->smooth1);
    c64_state_put_f32(writer, sid->smooth2);
    c64_state_put_f32(writer, sid->blocker_input);
    c64_state_put_f32(writer, sid->blocker_output);
    for (unsigned i = 0; i < 3; i++) {
        const C64SidVoice* voice = &sid->voices[i];

        c64_state_put_u8(writer, voice->gate_wait);
        c64_state_put_u8(writer, voice->step_wait);
        c64_state_put_u8(writer, voice->level_read);
        c64_state_put_u16(writer, voice->held);
        c64_state_put_u32(writer, voice->fade);
    }
    for (unsigned i = 0; i < 3; i++) {
        c64_state_put_u32(writer, sid->voices[i].noise_fade);
        c64_state_put_u8(writer, sid->voices[i].shift_wait);
        c64_state_put_u32(writer, sid->voices[i].wave_phase);
    }
}

bool c64_sid_load_state(C64Sid* sid, C64StateReader* reader, uint16_t version) {
    for (unsigned i = 0; i < 3; i++) {
        C64SidVoice* voice = &sid->voices[i];

        voice->phase = c64_state_get_u32_max(reader, 0xFFFFFFu);
        voice->noise = c64_state_get_u32_max(reader, 0x7FFFFFu);
        voice->msb_rose = c64_state_get_bool(reader);
        voice->frequency = c64_state_get_u16(reader);
        voice->pulse_width = c64_state_get_u16_max(reader, 0xFFFu);
        voice->control = c64_state_get_u8(reader);
        voice->attack_decay = c64_state_get_u8(reader);
        voice->sustain_release = c64_state_get_u8(reader);
        voice->state = (C64SidEnvelope)c64_state_get_u8_max(reader, C64_ENV_RELEASE);
        voice->level = c64_state_get_u8(reader);
        voice->rate_count = c64_state_get_u16_max(reader, 0x7FFFu);
        voice->exp_count = c64_state_get_u8(reader);
        voice->exp_period = c64_state_get_u8(reader);
        voice->hold_zero = c64_state_get_bool(reader);
        if (voice->exp_period == 0) {
            reader->error = true; /* it counts up to this, so zero cannot be a state */
        }
    }
    sid->cutoff = c64_state_get_u16_max(reader, 0x7FFu);
    sid->routing = c64_state_get_u8(reader);
    sid->mode = c64_state_get_u8(reader);
    sid->bus = c64_state_get_u8(reader);
    sid->low = c64_state_get_f32(reader, FILTER_STATE_LIMIT);
    sid->band = c64_state_get_f32(reader, FILTER_STATE_LIMIT);
    sid->sample_phase = c64_state_get_u64(reader);
    sid->smooth1 = c64_state_get_f32(reader, FILTER_STATE_LIMIT);
    sid->smooth2 = c64_state_get_f32(reader, FILTER_STATE_LIMIT);
    sid->blocker_input = c64_state_get_f32(reader, FILTER_STATE_LIMIT);
    sid->blocker_output = c64_state_get_f32(reader, FILTER_STATE_LIMIT);
    for (unsigned i = 0; i < 3; i++) {
        C64SidVoice* voice = &sid->voices[i];

        if (version >= 2) {
            voice->gate_wait = c64_state_get_u8_max(reader, ATTACK_WAIT);
            voice->step_wait = c64_state_get_u8_max(reader, STEP_WAIT + 1u);
            voice->level_read = c64_state_get_u8(reader);
            voice->held = c64_state_get_u16_max(reader, 0xFFFu);
            voice->fade = c64_state_get_u32_max(reader, FADE_8580);
        } else {
            voice->gate_wait = 0;
            voice->step_wait = 0;
            voice->level_read = voice->level;
            voice->held = 0x800;
            voice->fade = 0;
        }
    }
    for (unsigned i = 0; i < 3; i++) {
        /* Older states reset the register as soon as the test bit was set, so none is due. */
        sid->voices[i].noise_fade =
            version >= 3 ? c64_state_get_u32_max(reader, NOISE_FADE_8580) : 0;
        sid->voices[i].shift_wait = version >= 3 ? c64_state_get_u8_max(reader, SHIFT_WAIT) : 0;
        sid->voices[i].wave_phase =
            version >= 3 ? c64_state_get_u32_max(reader, PHASE_MASK) : sid->voices[i].phase;
    }
    if (sid->sample_phase >= sid->clock_hz) {
        reader->error = true; /* a sample is due before it can build up this much */
    }
    /* The filter's coefficients follow from the registers, so a state cannot make them unstable. */
    update_filter(sid);
    return !reader->error;
}
