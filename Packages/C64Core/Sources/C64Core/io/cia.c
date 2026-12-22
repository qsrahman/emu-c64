#include "io/cia.h"

#include <string.h>

enum {
    REG_PRA,
    REG_PRB,
    REG_DDRA,
    REG_DDRB,
    REG_TA_LOW,
    REG_TA_HIGH,
    REG_TB_LOW,
    REG_TB_HIGH,
    REG_TENTHS,
    REG_SECONDS,
    REG_MINUTES,
    REG_HOURS,
    REG_SERIAL,
    REG_ICR,
    REG_CRA,
    REG_CRB
};

enum { FLAG_TA = 0x01, FLAG_TB = 0x02, FLAG_ALARM = 0x04, FLAG_SERIAL = 0x08 };

/* Control register bits. */
enum {
    CR_START = 0x01,
    CR_PB_OUTPUT = 0x02,
    CR_PB_TOGGLE = 0x04,
    CR_ONESHOT = 0x08,
    CR_LOAD = 0x10, /* a strobe: reads back as 0 */
    CRA_CNT = 0x20,
    CRA_SERIAL_OUT = 0x40,
    CRA_50HZ = 0x80,
    CRB_INPUT = 0x60,
    CRB_FROM_TA = 0x40, /* with bit 5: only while CNT is high, which it always is here */
    CRB_ALARM = 0x80
};

/* count_pipe stages: 1 and 2 are requests on their way, 4 means reload may happen at zero, 8 means
 * decrement now. */
#define COUNT_STAGES 0x0Fu

/* serial_pipe stages, and the one at which the serial flag is set. */
#define SERIAL_STAGES 0x07u
#define SERIAL_FLAG_STAGE 0x04u

/* serial_edge values. */
enum { EDGE_NONE, EDGE_TOGGLE, EDGE_SKIP };

#define CNT_HISTORY 0x07u

void c64_cia_init(C64Cia* cia, unsigned cycles_per_mains_tick) {
    memset(cia, 0, sizeof *cia);
    cia->clock.cycles_per_tick = cycles_per_mains_tick;
    c64_cia_reset(cia);
}

void c64_cia_reset(C64Cia* cia) {
    const unsigned cycles_per_tick = cia->clock.cycles_per_tick;

    memset(cia, 0, sizeof *cia);
    cia->a.latch = cia->a.counter = 0xFFFF;
    cia->b.latch = cia->b.counter = 0xFFFF;
    cia->clock.cycles_per_tick = cycles_per_tick;
    cia->clock.cycles = cycles_per_tick;
    cia->clock.time[3] = 0x01; /* 1:00:00.0 */
    cia->clock.stopped = true;
    cia->cnt = true;
    cia->cnt_history = CNT_HISTORY;
}

/* Whether a timer counts CPU cycles, as opposed to timer A or the CNT pin. */
static bool counts_cycles(const C64CiaTimer* timer, bool is_b) {
    return (timer->control & (is_b ? CRB_INPUT : CRA_CNT)) == 0;
}

/* Returns true on underflow. */
static bool timer_tick(C64CiaTimer* timer, bool is_b) {
    bool underflow;

    timer->pulse = false;
    if (timer->count_pipe & 8u) {
        timer->counter--;
    }
    underflow = timer->counter == 0 && (timer->count_pipe & 4u) != 0;
    if (underflow) {
        if (timer->oneshot_pipe || (timer->control & CR_ONESHOT)) {
            timer->control &= (C64Byte)~CR_START;
            timer->count_pipe &= ~7u;
        }
        timer->load_pipe |= 2u;
        timer->toggle = !timer->toggle;
        timer->pulse = true;
    }
    if (timer->load_pipe & 2u) {
        timer->counter = timer->latch;
        timer->count_pipe &= ~4u; /* the reload takes the place of a count */
    }
    timer->count_pipe = (timer->count_pipe << 1) & COUNT_STAGES;
    if ((timer->control & CR_START) && counts_cycles(timer, is_b)) {
        timer->count_pipe |= 1u;
    }
    timer->load_pipe = (timer->load_pipe << 1) & 3u;
    timer->oneshot_pipe = (timer->control & CR_ONESHOT) != 0;
    return underflow;
}

/* Each digit of the clock is a binary counter that carries by comparing for one value, so a digit
 * written with something that is not BCD counts on and wraps at its width without carrying. */
static bool count_digit(unsigned* digit, unsigned last, unsigned width_mask) {
    if (*digit == last) {
        *digit = 0;
        return true;
    }
    *digit = (*digit + 1u) & width_mask;
    return false;
}

/* Seconds and minutes. Returns true on the carry out. */
static bool advance_sixty(C64Byte* value) {
    unsigned low = *value & 0x0Fu;
    unsigned high = (*value >> 4) & 0x07u;
    const bool carry = count_digit(&low, 9, 0x0F) && count_digit(&high, 5, 0x07);

    *value = (C64Byte)((high << 4) | low);
    return carry;
}

/* The hours run 1 to 12, and AM and PM change on the way into 12. */
static void advance_hours(C64Byte* hours) {
    C64Byte pm = *hours & 0x80u;
    C64Byte hour = *hours & 0x1Fu;

    if (hour == 0x12) {
        hour = 0x01;
    } else if (hour == 0x09) {
        hour = 0x10;
    } else {
        hour = (C64Byte)((hour & 0x10u) | ((hour + 1u) & 0x0Fu));
        if (hour == 0x12) {
            pm ^= 0x80u;
        }
    }
    *hours = (C64Byte)(pm | hour);
}

static bool clock_matches(const C64CiaClock* clock) {
    return memcmp(clock->time, clock->alarm, sizeof clock->time) == 0;
}

/* The alarm flag is set when the time and the alarm become equal, whether the clock counted there
 * or one of them was written. */
static void check_alarm(C64Cia* cia, bool matched_before) {
    if (!matched_before && clock_matches(&cia->clock)) {
        cia->flags |= FLAG_ALARM;
    }
}

static void clock_tick(C64Cia* cia) {
    C64CiaClock* clock = &cia->clock;

    if (--clock->cycles != 0) {
        return;
    }
    clock->cycles = clock->cycles_per_tick;
    if (clock->stopped) {
        return;
    }
    /* A six-state counter divides the mains by five or six, as software says. It compares for
     * equality only, so a change to 50 Hz after it has passed four costs a whole round. */
    if (clock->mains_ticks != ((cia->a.control & CRA_50HZ) ? 4u : 5u)) {
        clock->mains_ticks = (clock->mains_ticks + 1u) % 6u;
        return;
    }
    clock->mains_ticks = 0;

    const bool matched = clock_matches(clock);
    unsigned tenths = clock->time[0];
    if (count_digit(&tenths, 9, 0x0F) && advance_sixty(&clock->time[1]) &&
        advance_sixty(&clock->time[2])) {
        advance_hours(&clock->time[3]);
    }
    clock->time[0] = (C64Byte)tenths;
    check_alarm(cia, matched);
}

/* Serial output. Timer A clocks CNT, which changes two cycles after an underflow; a byte takes
 * sixteen changes and raises the flag at the fifteenth, as its last bit goes out. An underflow in
 * the cycle after another is lost, and so are all that follow without a gap, so a latch of zero
 * moves CNT once. The SP pin is not connected to anything here, so no data is kept. The rules
 * were checked against the VICE project's cia-sdr test programs and the behaviour of its CIA. */
static void serial_tick(C64Cia* cia, bool underflow) {
    /* serial_edge holds the last two cycles' requests, two bits each. */
    const unsigned last = cia->serial_edge & 3u;
    const unsigned edge = cia->serial_edge >> 2;
    unsigned next = EDGE_NONE;
    if (underflow && (cia->a.control & CRA_SERIAL_OUT) != 0 &&
        (cia->serial_left != 0 || cia->serial_pending)) {
        next = last == EDGE_NONE ? EDGE_TOGGLE : EDGE_SKIP;
    }
    cia->serial_edge = (last << 2) | next;
    /* A written byte reaches an idle shift register a cycle later. One written after the flag
     * goes in behind the last half cycle; any other waits for the flag. */
    if (cia->serial_write) {
        cia->serial_write = false;
        if (cia->serial_left == 0) {
            cia->serial_left = 16;
        } else if (cia->serial_left == 1) {
            cia->serial_left = 17;
        } else {
            cia->serial_pending = true;
        }
    }
    if (edge == EDGE_TOGGLE) {
        cia->cnt = true;
        if (cia->serial_left != 0 && (--cia->serial_left & 1u) != 0) {
            cia->cnt = false;
            if (cia->serial_left == 1) {
                cia->serial_pipe |= 1u;
                if (cia->serial_pending) {
                    cia->serial_pending = false;
                    cia->serial_left = 17;
                }
            }
        }
    }
    cia->cnt_history = ((cia->cnt_history << 1) | (cia->cnt ? 1u : 0u)) & CNT_HISTORY;
    if (cia->serial_pipe & SERIAL_FLAG_STAGE) {
        cia->flags |= FLAG_SERIAL;
    }
    cia->serial_pipe = (cia->serial_pipe << 1) & SERIAL_STAGES;
}

/* Turning the port around drops what was being shifted, and can raise the flag: in mid byte, or
 * on the way back after CNT was caught low or about to change. */
static void turn_serial_port(C64Cia* cia, bool to_output) {
    const bool mid_byte = (cia->serial_left > 1 && cia->serial_left < 15) ||
                          (cia->serial_left == 15 && (cia->cnt_history & 4u) == 0);
    bool raise = mid_byte;

    if (!to_output) {
        cia->serial_cut = (cia->cnt_history & 6u) != 6u ||
                          (cia->serial_left != 2 && (cia->serial_edge >> 2) == EDGE_TOGGLE);
    } else if (cia->serial_cut) {
        cia->serial_cut = false;
        raise = true;
    }
    if (raise) {
        cia->serial_pipe |= 2u; /* as far along as a flag raised in this cycle */
    }
    cia->serial_left = 0;
    cia->serial_pending = false;
    cia->serial_edge = EDGE_NONE;
    cia->cnt = true;
}

void c64_cia_tick(C64Cia* cia) {
    const bool a = timer_tick(&cia->a, false);

    if (a) {
        cia->flags |= FLAG_TA;
        if ((cia->b.control & (CRB_FROM_TA | CR_START)) == (CRB_FROM_TA | CR_START)) {
            cia->b.count_pipe |= 2u;
        }
    }
    /* The 6526 loses a timer B flag that would be set in the cycle after the interrupt register
     * was read. The interrupt it causes still happens. */
    C64Byte lost = 0;
    if (timer_tick(&cia->b, true)) {
        if (cia->icr_read) {
            lost = FLAG_TB;
        } else {
            cia->flags |= FLAG_TB;
        }
    }
    cia->icr_read = false;
    clock_tick(cia);
    serial_tick(cia, a);

    if (cia->irq_pipe & 2u) {
        cia->irq = true;
    }
    cia->irq_pipe = (cia->irq_pipe << 1) & 2u;
    if (((cia->flags | lost) & cia->mask) != 0 && !cia->irq) {
        cia->irq_pipe |= 2u; /* takes effect in the next cycle */
    }
}

C64Byte c64_cia_output_a(const C64Cia* cia) {
    return (C64Byte)(cia->port_a | ~cia->ddr_a);
}

/* A timer set to drive its port B pin overrides the port. */
static C64Byte timer_output(const C64CiaTimer* timer, C64Byte pins, unsigned bit) {
    if ((timer->control & CR_PB_OUTPUT) == 0) {
        return pins;
    }
    const bool high = (timer->control & CR_PB_TOGGLE) ? timer->toggle : timer->pulse;
    return (C64Byte)(high ? pins | bit : pins & ~bit);
}

C64Byte c64_cia_output_b(const C64Cia* cia) {
    C64Byte pins = (C64Byte)(cia->port_b | ~cia->ddr_b);
    pins = timer_output(&cia->a, pins, 0x40);
    return timer_output(&cia->b, pins, 0x80);
}

C64Byte c64_cia_peek(const C64Cia* cia, unsigned reg, C64Byte pins_a, C64Byte pins_b) {
    reg &= 0x0Fu;
    switch (reg) {
        case REG_PRA:
            return pins_a;
        case REG_PRB:
            return pins_b;
        case REG_DDRA:
            return cia->ddr_a;
        case REG_DDRB:
            return cia->ddr_b;
        case REG_TA_LOW:
            return (C64Byte)cia->a.counter;
        case REG_TA_HIGH:
            return (C64Byte)(cia->a.counter >> 8);
        case REG_TB_LOW:
            return (C64Byte)cia->b.counter;
        case REG_TB_HIGH:
            return (C64Byte)(cia->b.counter >> 8);
        case REG_TENTHS:
        case REG_SECONDS:
        case REG_MINUTES:
        case REG_HOURS:
            return (cia->clock.latched ? cia->clock.latch : cia->clock.time)[reg - REG_TENTHS];
        case REG_SERIAL:
            return cia->serial;
        case REG_ICR:
            return (C64Byte)(cia->flags | (cia->irq ? 0x80u : 0u));
        case REG_CRA:
            return cia->a.control;
        default:
            return cia->b.control;
    }
}

C64Byte c64_cia_read(C64Cia* cia, unsigned reg, C64Byte pins_a, C64Byte pins_b) {
    reg &= 0x0Fu;
    if (reg == REG_HOURS && !cia->clock.latched) {
        memcpy(cia->clock.latch, cia->clock.time, sizeof cia->clock.latch);
        cia->clock.latched = true;
    }
    const C64Byte value = c64_cia_peek(cia, reg, pins_a, pins_b);
    if (reg == REG_TENTHS) {
        cia->clock.latched = false;
    } else if (reg == REG_ICR) {
        cia->icr_read = true;
        cia->flags = 0;
        cia->irq = false;
        cia->irq_pipe = 0;
    }
    return value;
}

static void write_control(C64CiaTimer* timer, bool is_b, C64Byte value) {
    const bool was_running = (timer->control & CR_START) != 0;

    timer->control = (C64Byte)(value & ~CR_LOAD);
    if (value & CR_LOAD) {
        timer->load_pipe |= 1u;
    }
    if ((value & CR_START) && counts_cycles(timer, is_b)) {
        timer->count_pipe |= 3u;
        if (!was_running) {
            timer->toggle = true;
        }
    } else {
        timer->count_pipe &= ~3u; /* the counts already further along still happen */
    }
}

/* The CPU writes after the timers have run. A latch byte written in the cycle of a reload still
 * reaches the counter, as it does on the chip. */
static void write_latch(C64CiaTimer* timer, uint16_t latch) {
    timer->latch = latch;
    if (timer->pulse) {
        timer->counter = latch;
    }
}

static void write_timer_low(C64CiaTimer* timer, C64Byte value) {
    write_latch(timer, (uint16_t)((timer->latch & 0xFF00u) | value));
}

static void write_timer_high(C64CiaTimer* timer, C64Byte value) {
    write_latch(timer, (uint16_t)((timer->latch & 0x00FFu) | ((unsigned)value << 8)));
    if ((timer->control & CR_START) == 0) {
        timer->load_pipe |= 1u; /* a stopped timer takes the new value */
    }
}

static void write_clock(C64Cia* cia, unsigned part, C64Byte value) {
    static const C64Byte masks[4] = { 0x0F, 0x7F, 0x7F, 0x9F };
    C64CiaClock* clock = &cia->clock;
    const bool matched = clock_matches(clock);

    value &= masks[part];
    if (cia->b.control & CRB_ALARM) {
        clock->alarm[part] = value;
    } else {
        if (part == 3) {
            /* Writing 12 to the hours flips AM and PM. */
            if ((value & 0x1Fu) == 0x12) {
                value ^= 0x80u;
            }
            clock->stopped = true;
        } else if (part == 0 && clock->stopped) {
            /* Only a stopped clock restarts its mains divider. */
            clock->stopped = false;
            clock->mains_ticks = 0;
        }
        clock->time[part] = value;
    }
    check_alarm(cia, matched);
}

void c64_cia_write(C64Cia* cia, unsigned reg, C64Byte value) {
    reg &= 0x0Fu;
    switch (reg) {
        case REG_PRA:
            cia->port_a = value;
            break;
        case REG_PRB:
            cia->port_b = value;
            break;
        case REG_DDRA:
            cia->ddr_a = value;
            break;
        case REG_DDRB:
            cia->ddr_b = value;
            break;
        case REG_TA_LOW:
            write_timer_low(&cia->a, value);
            break;
        case REG_TA_HIGH:
            write_timer_high(&cia->a, value);
            break;
        case REG_TB_LOW:
            write_timer_low(&cia->b, value);
            break;
        case REG_TB_HIGH:
            write_timer_high(&cia->b, value);
            break;
        case REG_TENTHS:
        case REG_SECONDS:
        case REG_MINUTES:
        case REG_HOURS:
            write_clock(cia, reg - REG_TENTHS, value);
            break;
        case REG_SERIAL:
            cia->serial = value;
            if (cia->a.control & CRA_SERIAL_OUT) {
                cia->serial_write = true;
            }
            break;
        case REG_ICR:
            if (value & 0x80u) {
                cia->mask |= value & 0x1Fu;
            } else {
                cia->mask &= (C64Byte)~value;
            }
            break;
        case REG_CRA:
            if ((value ^ cia->a.control) & CRA_SERIAL_OUT) {
                turn_serial_port(cia, (value & CRA_SERIAL_OUT) != 0);
            }
            write_control(&cia->a, false, value);
            break;
        default:
            write_control(&cia->b, true, value);
            break;
    }
}

/* ---- save states ---- */

static void save_timer(const C64CiaTimer* timer, C64StateWriter* writer) {
    c64_state_put_u16(writer, timer->counter);
    c64_state_put_u16(writer, timer->latch);
    c64_state_put_u8(writer, timer->control);
    c64_state_put_u32(writer, timer->count_pipe);
    c64_state_put_u32(writer, timer->load_pipe);
    c64_state_put_bool(writer, timer->oneshot_pipe);
    c64_state_put_bool(writer, timer->toggle);
    c64_state_put_bool(writer, timer->pulse);
}

static void load_timer(C64CiaTimer* timer, C64StateReader* reader) {
    timer->counter = c64_state_get_u16(reader);
    timer->latch = c64_state_get_u16(reader);
    timer->control = c64_state_get_u8(reader);
    timer->count_pipe = c64_state_get_u32_max(reader, COUNT_STAGES);
    timer->load_pipe = c64_state_get_u32_max(reader, 3);
    timer->oneshot_pipe = c64_state_get_bool(reader);
    timer->toggle = c64_state_get_bool(reader);
    timer->pulse = c64_state_get_bool(reader);
}

void c64_cia_save_state(const C64Cia* cia, C64StateWriter* writer) {
    c64_state_put_u8(writer, cia->port_a);
    c64_state_put_u8(writer, cia->port_b);
    c64_state_put_u8(writer, cia->ddr_a);
    c64_state_put_u8(writer, cia->ddr_b);
    save_timer(&cia->a, writer);
    save_timer(&cia->b, writer);
    c64_state_put_bytes(writer, cia->clock.time, sizeof cia->clock.time);
    c64_state_put_bytes(writer, cia->clock.alarm, sizeof cia->clock.alarm);
    c64_state_put_bytes(writer, cia->clock.latch, sizeof cia->clock.latch);
    c64_state_put_bool(writer, cia->clock.latched);
    c64_state_put_bool(writer, cia->clock.stopped);
    c64_state_put_u32(writer, cia->clock.cycles);
    c64_state_put_u32(writer, cia->clock.mains_ticks);
    c64_state_put_u8(writer, cia->serial);
    c64_state_put_u32(writer, cia->serial_left);
    c64_state_put_u8(writer, cia->flags);
    c64_state_put_u8(writer, cia->mask);
    c64_state_put_u32(writer, cia->irq_pipe);
    c64_state_put_bool(writer, cia->irq);
    c64_state_put_bool(writer, cia->serial_pending);
    c64_state_put_u32(writer, cia->serial_pipe);
    c64_state_put_bool(writer, cia->icr_read);
    c64_state_put_bool(writer, cia->serial_write);
    c64_state_put_u32(writer, cia->serial_edge);
    c64_state_put_bool(writer, cia->cnt);
    c64_state_put_u32(writer, cia->cnt_history);
    c64_state_put_bool(writer, cia->serial_cut);
}

bool c64_cia_load_state(C64Cia* cia, C64StateReader* reader, uint16_t version) {
    cia->port_a = c64_state_get_u8(reader);
    cia->port_b = c64_state_get_u8(reader);
    cia->ddr_a = c64_state_get_u8(reader);
    cia->ddr_b = c64_state_get_u8(reader);
    load_timer(&cia->a, reader);
    load_timer(&cia->b, reader);
    c64_state_get_bytes(reader, cia->clock.time, sizeof cia->clock.time);
    c64_state_get_bytes(reader, cia->clock.alarm, sizeof cia->clock.alarm);
    c64_state_get_bytes(reader, cia->clock.latch, sizeof cia->clock.latch);
    cia->clock.latched = c64_state_get_bool(reader);
    cia->clock.stopped = c64_state_get_bool(reader);
    cia->clock.cycles = c64_state_get_u32_max(reader, cia->clock.cycles_per_tick);
    cia->clock.mains_ticks = c64_state_get_u32_max(reader, 6);
    cia->serial = c64_state_get_u8(reader);
    cia->serial_left = c64_state_get_u32_max(reader, 17);
    cia->flags = c64_state_get_u8(reader);
    cia->mask = c64_state_get_u8(reader);
    cia->irq_pipe = c64_state_get_u32_max(reader, 3);
    cia->irq = c64_state_get_bool(reader);
    /* Version 1 ends here: no byte could be waiting behind the one being shifted. */
    cia->serial_pending = version > 1 && c64_state_get_bool(reader);
    /* Version 2's flag pipeline was two stages longer. */
    cia->serial_pipe =
        version > 1 ? c64_state_get_u32_max(reader, version > 2 ? SERIAL_STAGES : 0x1F) : 0;
    cia->icr_read = version > 1 && c64_state_get_bool(reader);
    /* A version 2 flag further along than the pipeline now reaches is brought forward. */
    if (version < 3 && cia->serial_pipe > SERIAL_STAGES) {
        cia->serial_pipe = SERIAL_FLAG_STAGE;
    }
    cia->serial_write = version > 2 && c64_state_get_bool(reader);
    cia->serial_edge = version > 2 ? c64_state_get_u32_max(reader, 0x0F) : EDGE_NONE;
    cia->cnt = version > 2 ? c64_state_get_bool(reader) : true;
    cia->cnt_history = version > 2 ? c64_state_get_u32_max(reader, CNT_HISTORY) : CNT_HISTORY;
    cia->serial_cut = version > 2 && c64_state_get_bool(reader);
    if (version < 3) {
        /* An odd count is a low half cycle, and a byte waiting for an idle register has not
         * been loaded yet. */
        cia->cnt = (cia->serial_left & 1u) == 0;
        cia->cnt_history = cia->cnt ? CNT_HISTORY : 0;
        if (cia->serial_pending && cia->serial_left == 0) {
            cia->serial_pending = false;
            cia->serial_write = true;
        }
    }
    return !reader->error;
}
