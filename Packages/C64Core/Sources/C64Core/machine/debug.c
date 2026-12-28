/* What a debugger looks at and does: copies of the chips' state, memory, disassembly, breakpoints,
 * stepping, and the record of what the bus did. */
#include <string.h>

#include "core/error.h"
#include "machine/machine.h"
#include "machine/machine_internal.h"

/* Longer than any instruction, even with the VIC-II taking the bus at every chance. */
#define STEP_LIMIT 1000u

_Static_assert(sizeof((C64Instruction){ 0 }.text) >= M6502_DISASSEMBLY_SIZE,
               "the library's longest instruction text fits the public buffer");

static bool cpu_jammed(const C64Machine* m) {
    bool jammed;

    (void)m6502_is_jammed(&m->cpu, &jammed);
    return jammed;
}

/* The library takes new registers only between two instructions and cannot drop one half done, so
 * a jump first runs the instruction under way to its end. False if the CPU is jammed, which never
 * gets there. */
static bool run_to_boundary(C64Machine* m) {
    for (unsigned i = 0; i < STEP_LIMIT && !m->cpu_boundary; i++) {
        if (cpu_jammed(m)) {
            return false;
        }
        machine_run_cycle(m, m->cycles);
        m->cycles++;
    }
    return m->cpu_boundary;
}
#define OPCODE_JSR 0x20u
#define OPCODE_RTI 0x40u
#define OPCODE_RTS 0x60u
#define VECTOR_NMI 0xFFFAu
#define VECTOR_IRQ 0xFFFEu

_Static_assert(C64_TARGET_RAM == (int)C64_MAP_RAM && C64_TARGET_BASIC == (int)C64_MAP_BASIC &&
                   C64_TARGET_KERNAL == (int)C64_MAP_KERNAL &&
                   C64_TARGET_CHARGEN == (int)C64_MAP_CHARGEN && C64_TARGET_IO == (int)C64_MAP_IO,
               "the public targets follow the PLA's");

/* What a cycle did, as bits of the bus map. Reads are not kept: the CPU reads in nearly every
 * cycle, so tinting them would only hide the picture. */
#define MAP_WRITE 0x01u
#define MAP_DMA 0x02u

/* ---- state ---- */

static C64MemoryTarget target_of(const C64Machine* m, C64Word address) {
    const C64PlaTarget target = c64_pla_cpu_read(&m->lines, address);

    if (target == C64_MAP_ROML || target == C64_MAP_ROMH) {
        return C64_TARGET_CARTRIDGE;
    }
    return target == C64_MAP_OPEN ? C64_TARGET_OPEN : (C64MemoryTarget)target;
}

static void copy_vic(const C64Machine* m, C64VicDebug* out) {
    const C64VicII* vic = &m->vic;

    out->line = (C64Word)vic->line;
    out->cycle = (C64Byte)vic->cycle;
    for (unsigned r = 0; r < C64_VIC_REGISTERS; r++) {
        out->registers[r] = c64_vicii_peek(vic, r);
    }
    out->bank = (C64Word)((~(unsigned)c64_cia_output_a(&m->cia[1]) & 3u) << 14);
    out->screen = (C64Word)(out->bank | ((vic->registers[0x18] & 0xF0u) << 6));
    out->charset = (C64Word)(out->bank | ((vic->registers[0x18] & 0x0Eu) << 10));
    out->bitmap = (C64Word)(out->bank | ((vic->registers[0x18] & 0x08u) << 10));
    out->vc = (C64Word)vic->vc;
    out->vc_base = (C64Word)vic->vc_base;
    out->rc = (C64Byte)vic->rc;
    for (unsigned n = 0; n < 8; n++) {
        out->sprite_dma |= (C64Byte)(vic->sprites[n].dma ? 1u << n : 0u);
    }
    out->ba = vic->ba;
    out->irq = c64_vicii_irq(vic);
    out->bad_line = vic->bad_line;
    out->display_state = vic->display_state;
}

static void copy_cia(const C64Machine* m, unsigned chip, C64CiaDebug* out) {
    const C64Cia* cia = &m->cia[chip];

    machine_port_pins(m, chip, &out->port_a, &out->port_b);
    out->ddr_a = cia->ddr_a;
    out->ddr_b = cia->ddr_b;
    out->timer_a = cia->a.counter;
    out->latch_a = cia->a.latch;
    out->control_a = cia->a.control;
    out->timer_b = cia->b.counter;
    out->latch_b = cia->b.latch;
    out->control_b = cia->b.control;
    out->flags = cia->flags;
    out->mask = cia->mask;
    out->irq = cia->irq;
    memcpy(out->time, cia->clock.time, sizeof out->time);
    memcpy(out->alarm, cia->clock.alarm, sizeof out->alarm);
}

static void copy_sid(const C64Sid* sid, C64SidDebug* out) {
    for (unsigned i = 0; i < 3; i++) {
        const C64SidVoice* voice = &sid->voices[i];

        out->voices[i] = (C64VoiceDebug){ .frequency = voice->frequency,
                                          .pulse_width = voice->pulse_width,
                                          .control = voice->control,
                                          .attack_decay = voice->attack_decay,
                                          .sustain_release = voice->sustain_release,
                                          .level = voice->level,
                                          .phase = (C64Byte)voice->state };
    }
    out->cutoff = sid->cutoff;
    out->routing = sid->routing;
    out->mode_volume = sid->mode;
}

void c64_machine_get_debug_state(const C64Machine* machine, C64DebugState* out) {
    m6502_registers_t cpu;
    m6502_trace_t trace;
    C64Byte output;
    bool jammed;

    if (machine == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    out->cycles = machine->cycles;

    (void)m6502_get_registers(&machine->cpu, &cpu);
    (void)m6502_get_trace(&machine->cpu, &machine->cpu_cycle, &trace);
    (void)m6502_is_jammed(&machine->cpu, &jammed);
    out->cpu = (C64CpuDebug){
        .pc = cpu.pc,
        .instruction_address =
            machine->cpu_boundary ? cpu.pc : machine->instruction_address,
        .a = cpu.a,
        .x = cpu.x,
        .y = cpu.y,
        .sp = cpu.sp,
        .p = cpu.p,
        .instruction_cycle = (C64Byte)trace.step,
        .jammed = jammed,
        .port_direction = c64_machine_peek(machine, 0),
        .port_data = c64_machine_peek(machine, 1),
    };

    out->bank.loram = machine->lines.loram;
    out->bank.hiram = machine->lines.hiram;
    out->bank.charen = machine->lines.charen;
    out->bank.game = machine->lines.game;
    out->bank.exrom = machine->lines.exrom;
    for (unsigned page = 0; page < 16; page++) {
        out->bank.pages[page] = (C64Byte)target_of(machine, (C64Word)(page << 12));
    }

    copy_vic(machine, &out->vic);
    copy_cia(machine, 0, &out->cia[0]);
    copy_cia(machine, 1, &out->cia[1]);
    copy_sid(&machine->sid, &out->sid);

    /* CIA 2 port A bits 3 to 5 drive ATN, CLK and DATA through inverters. */
    output = (C64Byte)(machine->cia[1].port_a & machine->cia[1].ddr_a);
    out->iec.atn = (output & 0x08u) != 0;
    out->iec.clock = (output & 0x10u) != 0;
    out->iec.data = (output & 0x20u) != 0;
}

/* ---- memory and code ---- */

void c64_machine_read_memory(const C64Machine* machine, C64MemoryView view, C64Word address,
                             uint8_t* out, size_t count) {
    if (machine == NULL || out == NULL) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        const C64Word at = (C64Word)(address + i);

        out[i] =
            view == C64_VIEW_RAM ? c64_ram_read(machine->ram, at) : c64_machine_peek(machine, at);
    }
}

void c64_machine_write_memory(C64Machine* machine, C64MemoryView view, C64Word address,
                              uint8_t value) {
    if (machine == NULL) {
        return;
    }
    if (view == C64_VIEW_RAM) {
        c64_ram_write(machine->ram, address, value);
    } else {
        c64_machine_poke(machine, address, value);
    }
}

/* A CPU whose bus is only the RAM, for listing the code under the ROMs: the library disassembles
 * through the bus's peek, and the machine's own CPU peeks at what the CPU sees. */
static uint8_t ram_peek(void* context, uint16_t address) {
    return c64_ram_read(context, address);
}

static uint8_t no_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)context;
    (void)address;
    (void)kind;
    return 0;
}

static void no_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)context;
    (void)address;
    (void)value;
    (void)kind;
}

void c64_machine_disassemble(const C64Machine* machine, C64MemoryView view, C64Word address,
                             C64Instruction* out, size_t count) {
    m6502_t ram_cpu;
    const m6502_t* cpu;

    if (machine == NULL || out == NULL) {
        return;
    }
    cpu = &machine->cpu;
    if (view == C64_VIEW_RAM) {
        const m6502_bus_t bus = { .context = machine->ram,
                                  .read = no_read,
                                  .write = no_write,
                                  .peek = ram_peek };

        (void)m6502_init(&ram_cpu, &bus, NULL);
        cpu = &ram_cpu;
    }
    for (size_t i = 0; i < count; i++) {
        C64Instruction* instruction = &out[i];

        memset(instruction, 0, sizeof *instruction);
        instruction->address = address;
        c64_machine_read_memory(machine, view, address, instruction->bytes, 3);
        instruction->official = !m6502_get_opcode_info(instruction->bytes[0])->undocumented;
        (void)m6502_disassemble(cpu, address, instruction->text, sizeof instruction->text,
                                &instruction->length);
        address = (C64Word)(address + instruction->length);
    }
}

/* ---- breakpoints and stepping ---- */

static bool breakpoint_at(const C64Machine* m, C64Word address) {
    return (m->breakpoints[address >> 3] & (1u << (address & 7u))) != 0;
}

/* The index of the address's condition, or condition_count. */
static unsigned condition_of(const C64Machine* m, C64Word address) {
    unsigned i = 0;

    while (i < m->condition_count && m->conditions[i].address != address) {
        i++;
    }
    return i;
}

static void drop_condition(C64Machine* m, C64Word address) {
    const unsigned i = condition_of(m, address);

    if (i < m->condition_count) {
        m->conditions[i] = m->conditions[--m->condition_count];
    }
}

bool c64_machine_set_breakpoint_condition(C64Machine* machine, C64Word address,
                                          const C64Condition* condition) {
    if (machine == NULL || !breakpoint_at(machine, address)) {
        return false;
    }
    if (condition == NULL || condition->source == C64_IF_ALWAYS) {
        drop_condition(machine, address);
        return true;
    }
    const unsigned i = condition_of(machine, address);
    if (i == C64_MAX_CONDITIONS) {
        return false;
    }
    machine->conditions[i].address = address;
    machine->conditions[i].condition = *condition;
    if (i == machine->condition_count) {
        machine->condition_count++;
    }
    return true;
}

static bool condition_holds(const C64Machine* m, C64Word address, const m6502_registers_t* cpu) {
    const unsigned i = condition_of(m, address);
    unsigned value = 0;

    if (i == m->condition_count) {
        return true;
    }
    const C64Condition* condition = &m->conditions[i].condition;
    switch (condition->source) {
        case C64_IF_A:
            value = cpu->a;
            break;
        case C64_IF_X:
            value = cpu->x;
            break;
        case C64_IF_Y:
            value = cpu->y;
            break;
        case C64_IF_SP:
            value = cpu->sp;
            break;
        case C64_IF_P:
            value = cpu->p;
            break;
        case C64_IF_MEMORY:
            value = c64_machine_peek(m, condition->address);
            break;
        case C64_IF_ALWAYS:
            return true;
    }
    switch (condition->comparison) {
        case C64_EQUAL:
            return value == condition->value;
        case C64_NOT_EQUAL:
            return value != condition->value;
        case C64_LESS:
            return value < condition->value;
        case C64_GREATER:
            return value > condition->value;
    }
    return true;
}

void c64_machine_set_event_breaks(C64Machine* machine, unsigned interrupts, int raster_line) {
    if (machine != NULL) {
        machine->break_interrupts = interrupts & (C64_BREAK_IRQ | C64_BREAK_NMI);
        machine->break_line = raster_line;
        machine->event_pending = C64_STOP_NONE;
    }
}

void c64_machine_set_breakpoint(C64Machine* machine, C64Word address, bool enabled) {
    if (machine == NULL || breakpoint_at(machine, address) == enabled) {
        return;
    }
    if (!enabled) {
        drop_condition(machine, address);
    }
    machine->breakpoints[address >> 3] ^= (uint8_t)(1u << (address & 7u));
    machine->breakpoint_count += enabled ? 1u : -1u;
}

void c64_machine_clear_breakpoints(C64Machine* machine) {
    if (machine != NULL) {
        memset(machine->breakpoints, 0, sizeof machine->breakpoints);
        machine->breakpoint_count = 0;
        machine->condition_count = 0;
    }
}

static bool bit_at(const uint8_t* bits, C64Word address) {
    return (bits[address >> 3] & (1u << (address & 7u))) != 0;
}

static void put_bit(uint8_t* bits, C64Word address, bool value) {
    const uint8_t mask = (uint8_t)(1u << (address & 7u));

    bits[address >> 3] =
        (uint8_t)(value ? bits[address >> 3] | mask : bits[address >> 3] & (uint8_t)~mask);
}

void c64_machine_set_watchpoint(C64Machine* machine, C64Word address, unsigned access) {
    if (machine == NULL) {
        return;
    }
    const bool was = bit_at(machine->watch_read, address) || bit_at(machine->watch_write, address);
    const bool now = (access & (C64_WATCH_READ | C64_WATCH_WRITE)) != 0;

    put_bit(machine->watch_read, address, (access & C64_WATCH_READ) != 0);
    put_bit(machine->watch_write, address, (access & C64_WATCH_WRITE) != 0);
    if (now != was) {
        machine->watch_count += now ? 1u : -1u;
    }
    machine->watch_pending = false;
}

void c64_machine_clear_watchpoints(C64Machine* machine) {
    if (machine != NULL) {
        memset(machine->watch_read, 0, sizeof machine->watch_read);
        memset(machine->watch_write, 0, sizeof machine->watch_write);
        machine->watch_count = 0;
        machine->watch_pending = false;
    }
}

void c64_machine_get_watch_hit(const C64Machine* machine, C64WatchHit* out) {
    if (machine != NULL && out != NULL) {
        *out = machine->watch_hit;
    }
}

/* Remembers the first watched access of an instruction. */
static void check_watchpoints(C64Machine* m) {
    const C64CycleTrace* trace = &m->trace;

    if (m->watch_pending || trace->access == C64_BUS_NONE) {
        return;
    }
    const bool write = trace->access == C64_BUS_WRITE;
    if (bit_at(write ? m->watch_write : m->watch_read, trace->address)) {
        m->watch_pending = true;
        m->watch_hit = (C64WatchHit){ .address = trace->address,
                                      .value = trace->value,
                                      .write = write,
                                      .instruction_address = m->instruction_address };
    }
}

/* Notes an interrupt taking its vector, or the watched raster line beginning. */
static void check_events(C64Machine* m, unsigned line_before) {
    const C64CycleTrace* trace = &m->trace;

    if (trace->access == C64_BUS_READ) {
        if ((m->break_interrupts & C64_BREAK_IRQ) != 0 && trace->address == VECTOR_IRQ) {
            m->event_pending = C64_STOP_IRQ;
        } else if ((m->break_interrupts & C64_BREAK_NMI) != 0 && trace->address == VECTOR_NMI) {
            m->event_pending = C64_STOP_NMI;
        }
    }
    if (m->vic.line != line_before && (int)m->vic.line == m->break_line) {
        m->event_pending = C64_STOP_RASTER;
    }
}

/* Whether the instruction just run was the return that leaves the routine a step out began in: an
 * RTS or RTI, at least as far down the stack as then. */
static bool stepped_out(C64Machine* m, const m6502_registers_t* cpu) {
    const unsigned popped = (C64Byte)(cpu->sp - m->last_sp);
    const bool left = m->last_sp >= m->out_sp && ((m->last_opcode == OPCODE_RTS && popped == 2) ||
                                                  (m->last_opcode == OPCODE_RTI && popped == 3));

    m->last_sp = cpu->sp;
    m->last_opcode = c64_machine_peek(m, cpu->pc);
    return left;
}

/* Why to stop at the boundary the CPU has just reached. */
static C64Stop stop_at_boundary(C64Machine* m) {
    m6502_registers_t cpu;
    C64Stop stop = C64_STOP_NONE;

    (void)m6502_get_registers(&m->cpu, &cpu);
    const bool left = m->stepping_out && stepped_out(m, &cpu);
    if (m->watch_pending) {
        stop = C64_STOP_WATCHPOINT;
    } else if (m->breakpoint_count != 0 && breakpoint_at(m, cpu.pc) &&
               condition_holds(m, cpu.pc, &cpu)) {
        stop = C64_STOP_BREAKPOINT;
    } else if (m->event_pending != C64_STOP_NONE) {
        stop = m->event_pending;
    } else if (left) {
        stop = C64_STOP_STEP;
    } else if (m->stepping_over && cpu.pc == m->step_address && cpu.sp >= m->step_sp) {
        /* The stack check keeps a recursive call from ending the step one level too deep. */
        stop = C64_STOP_STEP;
    }
    if (stop != C64_STOP_NONE) {
        m->watch_pending = false;
        m->event_pending = C64_STOP_NONE;
        m->stepping_over = false;
        m->stepping_out = false;
    }
    return stop;
}

/* One cycle of a run that may stop. between says whether the CPU was between two instructions
 * before it, and is updated. */
static C64Stop debug_cycle(C64Machine* m, bool* between) {
    const unsigned line = m->vic.line;
    machine_run_cycle(m, m->cycles);
    m->cycles++;
    if (m->watch_count != 0) {
        check_watchpoints(m);
    }
    if (m->break_interrupts != 0 || m->break_line >= 0) {
        check_events(m, line);
    }
    /* Only on arriving: a CPU held at a boundary, or resuming from one, does not stop. */
    const bool now = m->cpu_boundary;
    const bool arrived = now && !*between;
    *between = now;
    return arrived ? stop_at_boundary(m) : C64_STOP_NONE;
}

C64Result c64_machine_run_debug(C64Machine* machine, uint64_t count, C64Stop* stop,
                                C64Error* error) {
    if (machine == NULL || stop == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    *stop = C64_STOP_NONE;
    if (machine->breakpoint_count == 0 && machine->watch_count == 0 && !machine->stepping_over &&
        !machine->stepping_out && machine->break_interrupts == 0 && machine->break_line < 0) {
        return c64_machine_run_cycles(machine, count, error);
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    bool between = machine->cpu_boundary;
    for (uint64_t i = 0; i < count && *stop == C64_STOP_NONE; i++) {
        *stop = debug_cycle(machine, &between);
    }
    return C64_RESULT_OK;
}

C64Result c64_machine_run_frame(C64Machine* machine, C64Stop* stop, C64Error* error) {
    if (machine == NULL || stop == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    *stop = C64_STOP_NONE;
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    const uint64_t frame = machine->frames_finished;
    bool between = machine->cpu_boundary;
    while (machine->frames_finished == frame && *stop == C64_STOP_NONE) {
        *stop = debug_cycle(machine, &between);
    }
    return C64_RESULT_OK;
}

C64Result c64_machine_step(C64Machine* machine, C64Error* error) {
    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    machine->watch_pending = false; /* stepping is already looking */
    machine->event_pending = C64_STOP_NONE;
    bool between = machine->cpu_boundary;
    for (unsigned i = 0; i < STEP_LIMIT; i++) {
        machine_run_cycle(machine, machine->cycles);
        machine->cycles++;
        const bool now = machine->cpu_boundary;
        if ((now && !between) || cpu_jammed(machine)) {
            break;
        }
        between = now;
    }
    return C64_RESULT_OK;
}

C64Result c64_machine_jump(C64Machine* machine, C64Word address, C64Error* error) {
    m6502_registers_t cpu;

    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    if (!run_to_boundary(machine)) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE,
                             "the CPU is jammed: only a reset gets it going");
    }
    (void)m6502_get_registers(&machine->cpu, &cpu);
    cpu.pc = address;
    (void)m6502_set_registers(&machine->cpu, &cpu);
    machine->stepping_over = false; /* a step over was waiting for a return that will not come */
    machine->stepping_out = false;
    return C64_RESULT_OK;
}

C64Result c64_machine_set_registers(C64Machine* machine, C64Byte a, C64Byte x, C64Byte y,
                                    C64Byte sp, C64Byte p, C64Error* error) {
    m6502_registers_t cpu;

    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    if (!run_to_boundary(machine)) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE,
                             "the CPU is jammed: only a reset gets it going");
    }
    (void)m6502_get_registers(&machine->cpu, &cpu);
    cpu.a = a;
    cpu.x = x;
    cpu.y = y;
    cpu.sp = sp;
    /* U reads as set and B is not a register bit. */
    cpu.p = p; /* the library sets U and clears B */
    (void)m6502_set_registers(&machine->cpu, &cpu);
    return C64_RESULT_OK;
}

bool c64_machine_begin_step_out(C64Machine* machine) {
    m6502_registers_t cpu;

    if (machine == NULL || !machine->powered) {
        return false;
    }
    (void)m6502_get_registers(&machine->cpu, &cpu);
    machine->stepping_over = false;
    machine->stepping_out = true;
    machine->out_sp = cpu.sp;
    machine->last_sp = cpu.sp;
    /* Part way through an instruction, what it is shows only at the next boundary. */
    machine->last_opcode = c64_machine_peek(
        machine, machine->cpu_boundary ? cpu.pc : machine->instruction_address);
    return true;
}

bool c64_machine_begin_step_over(C64Machine* machine) {
    m6502_registers_t cpu;

    if (machine == NULL || !machine->powered || !machine->cpu_boundary) {
        return false;
    }
    (void)m6502_get_registers(&machine->cpu, &cpu);
    if (c64_machine_peek(machine, cpu.pc) != OPCODE_JSR) {
        return false;
    }
    machine->stepping_over = true;
    machine->stepping_out = false;
    machine->step_address = (C64Word)(cpu.pc + 3u);
    machine->step_sp = cpu.sp;
    return true;
}

void c64_machine_run_to(C64Machine* machine, C64Word address) {
    if (machine != NULL) {
        machine->stepping_over = true;
        machine->stepping_out = false;
        machine->step_address = address;
        machine->step_sp = 0; /* however deep in the stack */
    }
}

void c64_machine_cancel_step_over(C64Machine* machine) {
    if (machine != NULL) {
        machine->stepping_over = false;
        machine->stepping_out = false;
    }
}

/* ---- the record of the bus ---- */

void c64_machine_set_debug_capture(C64Machine* machine, unsigned capture) {
    if (machine == NULL) {
        return;
    }
    capture &= C64_CAPTURE_TRACE | C64_CAPTURE_OVERLAY;
    /* What was recorded before a gap would read as if it led up to what comes after. */
    if ((capture & ~machine->capture & C64_CAPTURE_TRACE) != 0) {
        machine->history_count = 0;
        machine->history_next = 0;
    }
    if ((capture & ~machine->capture & C64_CAPTURE_OVERLAY) != 0) {
        memset(machine->bus_map, 0, sizeof machine->bus_map);
    }
    machine->capture = capture;
}

void machine_capture(C64Machine* m) {
    const C64CycleTrace* trace = &m->trace;

    if ((m->capture & C64_CAPTURE_TRACE) != 0) {
        m->history[m->history_next] = *trace;
        m->history_next = (m->history_next + 1u) % C64_TRACE_CAPACITY;
        if (m->history_count < C64_TRACE_CAPACITY) {
            m->history_count++;
        }
    }
    if ((m->capture & C64_CAPTURE_OVERLAY) != 0 && trace->raster_line < BUS_MAP_LINES &&
        trace->raster_cycle >= 1 && trace->raster_cycle <= C64_VIC_MAX_CYCLES) {
        unsigned did = trace->access == C64_BUS_WRITE ? MAP_WRITE : 0u;
        did |= trace->ba ? MAP_DMA : 0u;
        m->bus_map[trace->raster_line][trace->raster_cycle - 1u] = (uint8_t)did;
    }
}

size_t c64_machine_read_trace(const C64Machine* machine, C64CycleTrace* out, size_t count) {
    if (machine == NULL || out == NULL) {
        return 0;
    }
    if (count > machine->history_count) {
        count = machine->history_count;
    }
    const size_t first = (machine->history_next + C64_TRACE_CAPACITY - count) % C64_TRACE_CAPACITY;
    for (size_t i = 0; i < count; i++) {
        out[i] = machine->history[(first + i) % C64_TRACE_CAPACITY];
    }
    return count;
}

/* A third of the way to red where the VIC-II held the bus, and to yellow where the CPU wrote. The pixels are
 * BGRA. */
void machine_apply_overlay(C64Machine* m) {
    static const uint8_t red[3] = { 0x20, 0x20, 0xFF };
    static const uint8_t yellow[3] = { 0x20, 0xFF, 0xFF };
    uint8_t* pixels = m->vic.pixels;

    if (pixels == NULL) {
        return;
    }
    for (unsigned row = 0; row < m->vic.height; row++) {
        const unsigned line = (m->vic.first_line + row) % m->vic.lines;

        for (unsigned cycle = 1; cycle <= m->vic.cycles_per_line; cycle++) {
            const unsigned did = m->bus_map[line][cycle - 1u];
            const uint8_t* tint = (did & MAP_WRITE) != 0 ? yellow
                                  : (did & MAP_DMA) != 0 ? red
                                                         : NULL;
            if (tint == NULL) {
                continue;
            }
            const int column = c64_vicii_column(cycle);
            for (int x = column; x < column + 8; x++) {
                if (x >= 0 && x < C64_VIC_FRAME_WIDTH) {
                    uint8_t* pixel = pixels + 4u * (row * C64_VIC_FRAME_WIDTH + (unsigned)x);
                    for (unsigned channel = 0; channel < 3; channel++) {
                        pixel[channel] = (uint8_t)((2u * pixel[channel] + tint[channel]) / 3u);
                    }
                }
            }
        }
    }
}
