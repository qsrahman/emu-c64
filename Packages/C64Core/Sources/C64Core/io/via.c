#include "io/via.h"

enum {
    REG_ORB,
    REG_ORA,
    REG_DDRB,
    REG_DDRA,
    REG_T1C_L,
    REG_T1C_H,
    REG_T1L_L,
    REG_T1L_H,
    REG_T2C_L,
    REG_T2C_H,
    REG_SR,
    REG_ACR,
    REG_PCR,
    REG_IFR,
    REG_IER,
    REG_ORA_NO_HANDSHAKE
};

enum { FLAG_CA2 = 0x01, FLAG_CA1 = 0x02, FLAG_SR = 0x04, FLAG_CB2 = 0x08, FLAG_CB1 = 0x10 };
enum { FLAG_T2 = 0x20, FLAG_T1 = 0x40, FLAG_ANY = 0x80 };

enum { ACR_LATCH_A = 0x01, ACR_LATCH_B = 0x02, ACR_T2_COUNT = 0x20, ACR_T1_FREE = 0x40 };
enum { ACR_T1_PB7 = 0x80 };

/* PCR: CA1 is bit 0 (1 for a rising edge) and CA2 bits 3-1, CB1 bit 4 and CB2 bits 7-5. A control
 * line's mode is 0-3 as an input (falling or rising edge, with or without the flag being cleared
 * by a port access) and 4-7 as an output (handshake, pulse, low, high). */
#define MODE_INDEPENDENT(mode) ((mode) == 1u || (mode) == 3u)
#define MODE_OUTPUT(mode) ((mode) >= 4u)
#define MODE_RISING(mode) (((mode) & 2u) != 0)

static unsigned ca2_mode(const C64Via* via) {
    return (via->pcr >> 1) & 7u;
}

static unsigned cb2_mode(const C64Via* via) {
    return (via->pcr >> 5) & 7u;
}

/* What an output line is driven to when its mode is set: low and high are manual, and the
 * handshake and pulse modes rest high. */
static bool resting_level(unsigned mode) {
    return mode != 6u;
}

void c64_via_reset(C64Via* via) {
    /* The levels of the pins and control lines belong to the outside world and stay. */
    via->orb = via->ora = via->ddrb = via->ddra = 0;
    via->t1_counter = via->t1_latch = via->t2_counter = 0xFFFFu;
    via->t2_latch = 0xFF;
    via->sr = via->acr = via->pcr = via->ifr = via->ier = 0;
    via->t1_armed = via->t1_reload = via->t2_armed = via->t2_held = via->t2_reload =
        via->t2_pulses = false;
    via->t1_out = true;
    via->latch_a = via->latch_b = 0xFF;
    via->ca2_out = via->cb2_out = true;
    via->ca2_pulse = via->cb2_pulse = false;
    via->prev_pb6 = (via->in_b & 0x40u) != 0;
}

C64Byte c64_via_pins_a(const C64Via* via) {
    return (C64Byte)(via->ora | (C64Byte)~via->ddra);
}

C64Byte c64_via_pins_b(const C64Via* via) {
    C64Byte pins = (C64Byte)(via->orb | (C64Byte)~via->ddrb);

    if (via->acr & ACR_T1_PB7) {
        pins = (C64Byte)((pins & 0x7Fu) | (via->t1_out ? 0x80u : 0u));
    }
    return pins;
}

bool c64_via_ca2_pin(const C64Via* via) {
    return MODE_OUTPUT(ca2_mode(via)) ? via->ca2_out : true;
}

bool c64_via_cb2_pin(const C64Via* via) {
    return MODE_OUTPUT(cb2_mode(via)) ? via->cb2_out : true;
}

bool c64_via_irq(const C64Via* via) {
    return (via->ifr & via->ier & 0x7Fu) != 0;
}

void c64_via_set_ca1(C64Via* via, bool level) {
    if (level == via->ca1) {
        return;
    }
    via->ca1 = level;
    if (level == ((via->pcr & 0x01u) != 0)) {
        via->ifr |= FLAG_CA1;
        if (via->acr & ACR_LATCH_A) {
            via->latch_a = via->in_a;
        }
        if (ca2_mode(via) == 4u) { /* handshake: the line goes back high */
            via->ca2_out = true;
        }
    }
}

void c64_via_set_ca2(C64Via* via, bool level) {
    if (level == via->ca2) {
        return;
    }
    via->ca2 = level;
    if (!MODE_OUTPUT(ca2_mode(via)) && level == MODE_RISING(ca2_mode(via))) {
        via->ifr |= FLAG_CA2;
    }
}

void c64_via_set_cb1(C64Via* via, bool level) {
    if (level == via->cb1) {
        return;
    }
    via->cb1 = level;
    if (level == ((via->pcr & 0x10u) != 0)) {
        via->ifr |= FLAG_CB1;
        if (via->acr & ACR_LATCH_B) {
            via->latch_b = via->in_b;
        }
        if (cb2_mode(via) == 4u) {
            via->cb2_out = true;
        }
    }
}

void c64_via_set_cb2(C64Via* via, bool level) {
    if (level == via->cb2) {
        return;
    }
    via->cb2 = level;
    if (!MODE_OUTPUT(cb2_mode(via)) && level == MODE_RISING(cb2_mode(via))) {
        via->ifr |= FLAG_CB2;
    }
}

/* The shift register modes clocked by T2 (ACR bits 4-2: in, out free-running and out). */
static bool t2_clocks_shifter(const C64Via* via) {
    const unsigned mode = (via->acr >> 2) & 7u;

    return mode == 1u || mode == 4u || mode == 5u;
}

static void count_t2(C64Via* via) {
    if (via->t2_reload) { /* the low byte only; the high byte keeps counting its underflows */
        via->t2_counter = (uint16_t)((via->t2_counter & 0xFF00u) | via->t2_latch);
        via->t2_reload = false;
        return;
    }
    if (--via->t2_counter == 0xFFFFu && via->t2_armed) {
        via->ifr |= FLAG_T2;
        via->t2_armed = false;
    }
    via->t2_reload = t2_clocks_shifter(via) && (via->t2_counter & 0xFFu) == 0xFFu;
}

void c64_via_tick(C64Via* via) {
    const bool free_running = (via->acr & ACR_T1_FREE) != 0;

    if (via->ca2_pulse) {
        via->ca2_pulse = false;
        via->ca2_out = true;
    }
    if (via->cb2_pulse) {
        via->cb2_pulse = false;
        via->cb2_out = true;
    }

    if (via->t1_reload) {
        via->t1_counter = via->t1_latch; /* reloading takes the cycle the count would have used */
        via->t1_reload = false;
    } else if (--via->t1_counter == 0xFFFFu) {
        /* Only a write of the counter's high byte arms the timer; free-running mode keeps it
         * armed, and does not arm one that has already fired. */
        if (via->t1_armed) {
            via->ifr |= FLAG_T1;
            via->t1_out = !via->t1_out; /* in one-shot mode too */
        }
        via->t1_armed = via->t1_armed && free_running;
        via->t1_reload = true; /* one-shot mode reloads too; it only stops raising the flag */
    }

    if (via->t2_pulses) {
        const bool pb6 = (via->in_b & 0x40u) != 0;

        if (via->prev_pb6 && !pb6) {
            count_t2(via);
        }
        via->prev_pb6 = pb6;
    } else if (!via->t2_held) {
        count_t2(via);
    }
    via->t2_held = false;
    via->t2_pulses = (via->acr & ACR_T2_COUNT) != 0;
}

/* ---- registers ---- */

static C64Byte port_b(const C64Via* via) {
    const C64Byte inputs = (via->acr & ACR_LATCH_B) ? via->latch_b : via->in_b;
    C64Byte value = (C64Byte)((via->orb & via->ddrb) | (inputs & (C64Byte)~via->ddrb));

    if (via->acr & ACR_T1_PB7) { /* T1 reads back whatever the data direction */
        value = (C64Byte)((value & 0x7Fu) | (via->t1_out ? 0x80u : 0u));
    }
    return value;
}

static C64Byte port_a(const C64Via* via) {
    return (via->acr & ACR_LATCH_A) ? via->latch_a : via->in_a;
}

C64Byte c64_via_peek(const C64Via* via, unsigned reg) {
    switch (reg & 15u) {
        case REG_ORB:
            return port_b(via);
        case REG_ORA:
        case REG_ORA_NO_HANDSHAKE:
            return port_a(via);
        case REG_DDRB:
            return via->ddrb;
        case REG_DDRA:
            return via->ddra;
        case REG_T1C_L:
            return (C64Byte)via->t1_counter;
        case REG_T1C_H:
            return (C64Byte)(via->t1_counter >> 8);
        case REG_T1L_L:
            return (C64Byte)via->t1_latch;
        case REG_T1L_H:
            return (C64Byte)(via->t1_latch >> 8);
        case REG_T2C_L:
            return (C64Byte)via->t2_counter;
        case REG_T2C_H:
            return (C64Byte)(via->t2_counter >> 8);
        case REG_SR:
            return via->sr;
        case REG_ACR:
            return via->acr;
        case REG_PCR:
            return via->pcr;
        case REG_IFR:
            return (C64Byte)(via->ifr | ((via->ifr & via->ier & 0x7Fu) != 0 ? FLAG_ANY : 0u));
        default:
            return (C64Byte)(via->ier | 0x80u);
    }
}

/* A port access clears the flags of its control lines, except those of a line used as an
 * independent interrupt input. */
static void touch_port_a(C64Via* via) {
    via->ifr &= (C64Byte)~FLAG_CA1;
    if (!MODE_INDEPENDENT(ca2_mode(via))) {
        via->ifr &= (C64Byte)~FLAG_CA2;
    }
    const unsigned mode = ca2_mode(via);
    if (mode == 4u) { /* handshake: low until the next CA1 edge */
        via->ca2_out = false;
    } else if (mode == 5u) {
        via->ca2_out = false;
        via->ca2_pulse = true;
    }
}

static void touch_port_b(C64Via* via) {
    via->ifr &= (C64Byte)~FLAG_CB1;
    if (!MODE_INDEPENDENT(cb2_mode(via))) {
        via->ifr &= (C64Byte)~FLAG_CB2;
    }
}

C64Byte c64_via_read(C64Via* via, unsigned reg) {
    const C64Byte value = c64_via_peek(via, reg);

    switch (reg & 15u) {
        case REG_ORB:
            touch_port_b(via);
            break;
        case REG_ORA:
            touch_port_a(via);
            break;
        case REG_T1C_L:
            via->ifr &= (C64Byte)~FLAG_T1;
            break;
        case REG_T2C_L:
            via->ifr &= (C64Byte)~FLAG_T2;
            break;
        case REG_SR:
            via->ifr &= (C64Byte)~FLAG_SR;
            break;
        default:
            break;
    }
    return value;
}

void c64_via_write(C64Via* via, unsigned reg, C64Byte value) {
    switch (reg & 15u) {
        case REG_ORB:
            via->orb = value;
            touch_port_b(via);
            if (cb2_mode(via) == 4u) {
                via->cb2_out = false;
            } else if (cb2_mode(via) == 5u) {
                via->cb2_out = false;
                via->cb2_pulse = true;
            }
            break;
        case REG_ORA:
            via->ora = value;
            touch_port_a(via);
            break;
        case REG_ORA_NO_HANDSHAKE:
            via->ora = value;
            break;
        case REG_DDRB:
            via->ddrb = value;
            break;
        case REG_DDRA:
            via->ddra = value;
            break;
        case REG_T1C_L:
        case REG_T1L_L:
            via->t1_latch = (uint16_t)((via->t1_latch & 0xFF00u) | value);
            break;
        case REG_T1C_H:
            via->t1_latch = (uint16_t)((via->t1_latch & 0x00FFu) | ((unsigned)value << 8));
            via->t1_counter = via->t1_latch;
            via->ifr &= (C64Byte)~FLAG_T1;
            via->t1_armed = true;
            via->t1_reload = true; /* the value shows for a cycle before the count starts */
            via->t1_out = false;
            break;
        case REG_T1L_H:
            via->t1_latch = (uint16_t)((via->t1_latch & 0x00FFu) | ((unsigned)value << 8));
            via->ifr &= (C64Byte)~FLAG_T1;
            break;
        case REG_T2C_L:
            via->t2_latch = value;
            break;
        case REG_T2C_H:
            via->t2_counter = (uint16_t)(((unsigned)value << 8) | via->t2_latch);
            via->ifr &= (C64Byte)~FLAG_T2;
            via->t2_armed = true;
            via->t2_held = true;
            via->t2_reload = false;
            break;
        case REG_SR:
            via->sr = value;
            via->ifr &= (C64Byte)~FLAG_SR;
            break;
        case REG_ACR:
            if (value & (C64Byte)~via->acr & ACR_T1_PB7) {
                via->t1_out = true; /* putting T1 on PB7 starts the pin high */
            }
            via->acr = value;
            break;
        case REG_PCR:
            via->pcr = value;
            via->ca2_out = resting_level(ca2_mode(via));
            via->cb2_out = resting_level(cb2_mode(via));
            break;
        case REG_IFR:
            via->ifr &= (C64Byte) ~(value & 0x7Fu);
            break;
        default:
            if (value & 0x80u) {
                via->ier |= (C64Byte)(value & 0x7Fu);
            } else {
                via->ier &= (C64Byte) ~(value & 0x7Fu);
            }
            break;
    }
}

/* ---- save states ---- */

void c64_via_save_state(const C64Via* via, C64StateWriter* writer) {
    c64_state_put_u8(writer, via->orb);
    c64_state_put_u8(writer, via->ora);
    c64_state_put_u8(writer, via->ddrb);
    c64_state_put_u8(writer, via->ddra);
    c64_state_put_u16(writer, via->t1_counter);
    c64_state_put_u16(writer, via->t1_latch);
    c64_state_put_u16(writer, via->t2_counter);
    c64_state_put_u8(writer, via->t2_latch);
    c64_state_put_u8(writer, via->sr);
    c64_state_put_u8(writer, via->acr);
    c64_state_put_u8(writer, via->pcr);
    c64_state_put_u8(writer, via->ifr);
    c64_state_put_u8(writer, via->ier);
    c64_state_put_bool(writer, via->t1_armed);
    c64_state_put_bool(writer, via->t1_reload);
    c64_state_put_bool(writer, via->t1_out);
    c64_state_put_bool(writer, via->t2_armed);
    c64_state_put_u8(writer, via->in_a);
    c64_state_put_u8(writer, via->in_b);
    c64_state_put_bool(writer, via->ca1);
    c64_state_put_bool(writer, via->ca2);
    c64_state_put_bool(writer, via->cb1);
    c64_state_put_bool(writer, via->cb2);
    c64_state_put_u8(writer, via->latch_a);
    c64_state_put_u8(writer, via->latch_b);
    c64_state_put_bool(writer, via->ca2_out);
    c64_state_put_bool(writer, via->cb2_out);
    c64_state_put_bool(writer, via->ca2_pulse);
    c64_state_put_bool(writer, via->cb2_pulse);
    c64_state_put_bool(writer, via->prev_pb6);
}

bool c64_via_load_state(C64Via* via, C64StateReader* reader) {
    via->orb = c64_state_get_u8(reader);
    via->ora = c64_state_get_u8(reader);
    via->ddrb = c64_state_get_u8(reader);
    via->ddra = c64_state_get_u8(reader);
    via->t1_counter = c64_state_get_u16(reader);
    via->t1_latch = c64_state_get_u16(reader);
    via->t2_counter = c64_state_get_u16(reader);
    via->t2_latch = c64_state_get_u8(reader);
    via->sr = c64_state_get_u8(reader);
    via->acr = c64_state_get_u8(reader);
    via->pcr = c64_state_get_u8(reader);
    via->ifr = c64_state_get_u8_max(reader, 0x7F);
    via->ier = c64_state_get_u8_max(reader, 0x7F);
    via->t1_armed = c64_state_get_bool(reader);
    via->t1_reload = c64_state_get_bool(reader);
    via->t1_out = c64_state_get_bool(reader);
    via->t2_armed = c64_state_get_bool(reader);
    via->in_a = c64_state_get_u8(reader);
    via->in_b = c64_state_get_u8(reader);
    via->ca1 = c64_state_get_bool(reader);
    via->ca2 = c64_state_get_bool(reader);
    via->cb1 = c64_state_get_bool(reader);
    via->cb2 = c64_state_get_bool(reader);
    via->latch_a = c64_state_get_u8(reader);
    via->latch_b = c64_state_get_u8(reader);
    via->ca2_out = c64_state_get_bool(reader);
    via->cb2_out = c64_state_get_bool(reader);
    via->ca2_pulse = c64_state_get_bool(reader);
    via->cb2_pulse = c64_state_get_bool(reader);
    via->prev_pb6 = c64_state_get_bool(reader);
    via->t2_held = via->t2_reload = false;
    via->t2_pulses = (via->acr & ACR_T2_COUNT) != 0;
    return !reader->error;
}

void c64_via_save_delays(const C64Via* via, C64StateWriter* writer) {
    c64_state_put_bool(writer, via->t2_held);
    c64_state_put_bool(writer, via->t2_reload);
    c64_state_put_bool(writer, via->t2_pulses);
}

void c64_via_load_delays(C64Via* via, C64StateReader* reader) {
    via->t2_held = c64_state_get_bool(reader);
    via->t2_reload = c64_state_get_bool(reader);
    via->t2_pulses = c64_state_get_bool(reader);
}
