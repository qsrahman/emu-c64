/* The debugger: stepping, breakpoints, the copies it takes and the record of the bus. */
#include <string.h>

#include "C64Core.h"
#include "machine/machine.h"
#include "suites.h"
#include "unity.h"

static const uint8_t fingerprint[C64_SHA256_SIZE] = { 1 };
static C64Byte basic[C64_BASIC_SIZE];
static C64Byte kernal[C64_KERNAL_SIZE];
static C64Byte chargen[C64_CHARGEN_SIZE];
static C64Machine* machine;
static C64Error error;

/* $E000: LDA #$05 : JSR $E010 : STA $0400 : JMP $E000 */
static const C64Byte main_code[] = { 0xA9, 0x05, 0x20, 0x10, 0xE0, 0x8D,
                                     0x00, 0x04, 0x4C, 0x00, 0xE0 };
/* $E010: LDX #$03 : DEX : BNE $E012 : RTS */
static const C64Byte sub_code[] = { 0xA2, 0x03, 0xCA, 0xD0, 0xFD, 0x60 };

static void start(void) {
    static const C64FirmwareRole roles[] = { C64_FIRMWARE_BASIC, C64_FIRMWARE_KERNAL,
                                             C64_FIRMWARE_CHARGEN };
    const void* const images[] = { basic, kernal, chargen };
    const size_t sizes[] = { sizeof basic, sizeof kernal, sizeof chargen };
    const C64MachineModel model = { C64_VIDEO_PAL, C64_SID_6581 };

    memset(kernal, 0xEA, sizeof kernal);
    memcpy(kernal, main_code, sizeof main_code);
    memcpy(kernal + 0x10, sub_code, sizeof sub_code);
    kernal[0x1FFC] = 0x00;
    kernal[0x1FFD] = 0xE0;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_create(&model, &machine, &error));
    for (unsigned i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL_INT(
            C64_RESULT_OK,
            c64_machine_load_firmware(machine, roles[i], images[i], sizes[i], fingerprint, &error));
    }
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_power_on(machine, &error));
}

static void stop(void) {
    c64_machine_destroy(machine);
    machine = NULL;
}

static C64DebugState state(void) {
    C64DebugState result;
    c64_machine_get_debug_state(machine, &result);
    return result;
}

static void step(void) {
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_step(machine, &error));
}

static C64Stop run_debug(uint64_t cycles) {
    C64Stop why;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_debug(machine, cycles, &why, &error));
    return why;
}

static void test_step_out_runs_to_the_caller(void) {
    start();
    run_debug(8);                                      /* past the reset sequence */
    c64_machine_set_breakpoint(machine, 0xE012, true); /* inside the subroutine */
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    c64_machine_clear_breakpoints(machine);
    TEST_ASSERT_TRUE(c64_machine_begin_step_out(machine));
    TEST_ASSERT_EQUAL_INT(C64_STOP_STEP, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX16(0xE005, state().cpu.pc); /* after the JSR */
    stop();
}

static void test_registers_can_be_set_at_any_time(void) {
    start();
    run_debug(8);
    step();
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_set_registers(machine, 1, 2, 3, 0x80, 0xC3, &error));
    TEST_ASSERT_EQUAL_HEX8(1, state().cpu.a);
    TEST_ASSERT_EQUAL_HEX8(2, state().cpu.x);
    TEST_ASSERT_EQUAL_HEX8(3, state().cpu.y);
    TEST_ASSERT_EQUAL_HEX8(0x80, state().cpu.sp);
    TEST_ASSERT_EQUAL_HEX8(0xE3, state().cpu.p); /* U is always set */
    run_debug(1); /* into the next instruction: it is run to its end first */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_set_registers(machine, 9, 8, 7, 0x70, 0, &error));
    TEST_ASSERT_EQUAL_HEX8(9, state().cpu.a);
    TEST_ASSERT_EQUAL_HEX8(0x20, state().cpu.p); /* U is always set */
    stop();
}

static void test_a_condition_decides_whether_a_breakpoint_stops(void) {
    const C64Condition x_is_one = { C64_IF_X, C64_EQUAL, 0, 1 };
    const C64Condition stored = { C64_IF_MEMORY, C64_EQUAL, 0x0400, 0x05 };

    start();
    TEST_ASSERT_FALSE(c64_machine_set_breakpoint_condition(machine, 0xE012, &x_is_one));
    c64_machine_set_breakpoint(machine, 0xE012, true); /* DEX, with X at 3, 2 and 1 */
    TEST_ASSERT_TRUE(c64_machine_set_breakpoint_condition(machine, 0xE012, &x_is_one));
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX8(1, state().cpu.x);
    TEST_ASSERT_TRUE(c64_machine_set_breakpoint_condition(machine, 0xE012, &stored));
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX8(3, state().cpu.x); /* the next time round, after the STA */
    /* Removing the breakpoint takes its condition with it. */
    c64_machine_set_breakpoint(machine, 0xE012, false);
    c64_machine_set_breakpoint(machine, 0xE012, true);
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX8(2, state().cpu.x);
    stop();
}

static void test_events_stop_at_handlers_and_a_raster_line(void) {
    /* $C000: CLI : JMP $C001. $C100: the handler, which loops. */
    static const C64Byte code[] = { 0x58, 0x4C, 0x01, 0xC0 };
    static const C64Byte handler[] = { 0x4C, 0x00, 0xC1 };

    start();
    for (unsigned i = 0; i < sizeof code; i++) {
        c64_machine_poke(machine, (C64Word)(0xC000 + i), code[i]);
    }
    for (unsigned i = 0; i < sizeof handler; i++) {
        c64_machine_poke(machine, (C64Word)(0xC100 + i), handler[i]);
    }
    run_debug(8);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_jump(machine, 0xC000, &error));

    c64_machine_set_event_breaks(machine, 0, 100);
    TEST_ASSERT_EQUAL_INT(C64_STOP_RASTER, run_debug(100000));
    TEST_ASSERT_EQUAL_UINT(100, state().vic.line);

    c64_machine_set_event_breaks(machine, C64_BREAK_NMI, -1);
    c64_machine_set_key(machine, C64_KEY_RESTORE, true);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NMI, run_debug(1000));

    c64_machine_set_key(machine, C64_KEY_RESTORE, false);
    c64_machine_poke(machine, 0xC200, 0x00); /* BRK takes the IRQ vector */
    c64_machine_set_event_breaks(machine, C64_BREAK_IRQ, -1);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_jump(machine, 0xC200, &error));
    TEST_ASSERT_EQUAL_INT(C64_STOP_IRQ, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX16(0xEAEA, state().cpu.pc);

    c64_machine_set_event_breaks(machine, 0, -1);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));
    stop();
}

static void test_jump_sets_where_the_cpu_goes_next(void) {
    /* $C000: LDA #$42 : STA $C100 : JMP $C005, which is itself. */
    static const C64Byte code[] = { 0xA9, 0x42, 0x8D, 0x00, 0xC1, 0x4C, 0x05, 0xC0 };

    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_ARGUMENT, c64_machine_jump(NULL, 0xC000, &error));
    start();
    for (unsigned i = 0; i < sizeof code; i++) {
        c64_machine_poke(machine, (C64Word)(0xC000 + i), code[i]);
    }
    run_debug(100); /* part way through an instruction, most likely */
    const C64Byte sp = state().cpu.sp;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_jump(machine, 0xC000, &error));
    run_debug(40);
    TEST_ASSERT_EQUAL_HEX8(0x42, c64_machine_peek(machine, 0xC100));
    step(); /* to the end of the instruction under way */
    TEST_ASSERT_EQUAL_HEX16(0xC005, state().cpu.pc);
    TEST_ASSERT_EQUAL_HEX8(sp, state().cpu.sp);
    stop();

    TEST_ASSERT_EQUAL_INT(
        C64_RESULT_OK,
        c64_machine_create(&(C64MachineModel){ C64_VIDEO_PAL, C64_SID_6581 }, &machine, &error));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_INVALID_STATE, c64_machine_jump(machine, 0xC000, &error));
    stop();
}

static void test_step_runs_one_instruction(void) {
    start();
    step(); /* the reset sequence */
    TEST_ASSERT_EQUAL_HEX16(0xE000, state().cpu.pc);
    const C64Cycle before = state().cycles;
    step();
    TEST_ASSERT_EQUAL_HEX16(0xE002, state().cpu.pc);
    TEST_ASSERT_EQUAL_HEX8(0x05, state().cpu.a);
    TEST_ASSERT_EQUAL_UINT64(before + 2, state().cycles);
    step(); /* JSR goes in */
    TEST_ASSERT_EQUAL_HEX16(0xE010, state().cpu.pc);
    /* From the middle of an instruction, a step finishes it. */
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(machine, 1, &error));
    TEST_ASSERT_EQUAL_UINT8(1, state().cpu.instruction_cycle);
    TEST_ASSERT_EQUAL_HEX16(0xE011, state().cpu.pc); /* at the operand */
    TEST_ASSERT_EQUAL_HEX16(0xE010, state().cpu.instruction_address);
    step();
    TEST_ASSERT_EQUAL_HEX16(0xE012, state().cpu.pc);
    TEST_ASSERT_EQUAL_UINT8(0, state().cpu.instruction_cycle);
    stop();
}

static void test_breakpoints_stop_on_arrival_and_resume(void) {
    start();
    c64_machine_set_breakpoint(machine, 0xE012, true);
    c64_machine_set_breakpoint(machine, 0xE012, true); /* twice is once */
    for (unsigned left = 3; left > 0; left--) {
        TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
        TEST_ASSERT_EQUAL_HEX16(0xE012, state().cpu.pc);
        TEST_ASSERT_EQUAL_HEX8(left, state().cpu.x);
    }
    c64_machine_set_breakpoint(machine, 0xE012, false);
    const C64Cycle before = state().cycles;
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(100));
    TEST_ASSERT_EQUAL_UINT64(before + 100, state().cycles);
    c64_machine_set_breakpoint(machine, 0xE008, true);
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    c64_machine_clear_breakpoints(machine);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));
    stop();
}

static void test_step_over_stops_after_the_subroutine(void) {
    start();
    step();
    TEST_ASSERT_FALSE(c64_machine_begin_step_over(machine)); /* LDA is not a JSR */
    step();
    TEST_ASSERT_TRUE(c64_machine_begin_step_over(machine));
    TEST_ASSERT_EQUAL_INT(C64_STOP_STEP, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX16(0xE005, state().cpu.pc);
    TEST_ASSERT_EQUAL_HEX8(0x00, state().cpu.x);
    /* A breakpoint inside wins, and cancels the step. */
    c64_machine_set_breakpoint(machine, 0xE002, true);
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    c64_machine_set_breakpoint(machine, 0xE012, true);
    TEST_ASSERT_TRUE(c64_machine_begin_step_over(machine));
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX16(0xE012, state().cpu.pc);
    c64_machine_clear_breakpoints(machine);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));
    stop();
}

static void test_run_to_stops_on_arrival_at_any_depth(void) {
    start();
    step();
    c64_machine_run_to(machine, 0xE012); /* inside the subroutine, deeper in the stack */
    TEST_ASSERT_EQUAL_INT(C64_STOP_STEP, run_debug(1000));
    TEST_ASSERT_EQUAL_HEX16(0xE012, state().cpu.pc);
    /* Once only. */
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));
    c64_machine_run_to(machine, 0xE008);
    c64_machine_cancel_step_over(machine);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));
    stop();
}

static void test_watchpoints_stop_after_the_instruction(void) {
    C64WatchHit hit;

    start();
    c64_machine_set_watchpoint(machine, 0x0400, C64_WATCH_WRITE);
    TEST_ASSERT_EQUAL_INT(C64_STOP_WATCHPOINT, run_debug(1000));
    c64_machine_get_watch_hit(machine, &hit);
    TEST_ASSERT_EQUAL_HEX16(0x0400, hit.address);
    TEST_ASSERT_EQUAL_HEX8(0x05, hit.value);
    TEST_ASSERT_TRUE(hit.write);
    TEST_ASSERT_EQUAL_HEX16(0xE005, hit.instruction_address);
    TEST_ASSERT_EQUAL_HEX16(0xE008, state().cpu.pc); /* the instruction is finished */

    /* A read watchpoint does not see the write, and a removed one sees nothing. */
    c64_machine_set_watchpoint(machine, 0x0400, C64_WATCH_READ);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));
    c64_machine_set_watchpoint(machine, 0x0400, 0);
    c64_machine_set_watchpoint(machine, 0xE012, C64_WATCH_READ); /* an opcode fetch */
    TEST_ASSERT_EQUAL_INT(C64_STOP_WATCHPOINT, run_debug(1000));
    c64_machine_get_watch_hit(machine, &hit);
    TEST_ASSERT_FALSE(hit.write);
    TEST_ASSERT_EQUAL_HEX16(0xE012, hit.instruction_address);
    c64_machine_clear_watchpoints(machine);
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, run_debug(1000));

    /* Run one cycle at a time, the hit waits for the instruction to end. */
    c64_machine_set_watchpoint(machine, 0x0400, C64_WATCH_WRITE);
    C64Stop why = C64_STOP_NONE;
    for (unsigned i = 0; i < 1000 && why == C64_STOP_NONE; i++) {
        why = run_debug(1);
    }
    TEST_ASSERT_EQUAL_INT(C64_STOP_WATCHPOINT, why);
    stop();
}

static void test_run_frame_runs_to_the_end_of_a_frame(void) {
    C64Stop why;

    start();
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_frame(machine, &why, &error));
    const C64Cycle first = state().cycles;
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_frame(machine, &why, &error));
    TEST_ASSERT_EQUAL_INT(C64_STOP_NONE, why);
    TEST_ASSERT_EQUAL_UINT64(first + 63 * 312, state().cycles);
    c64_machine_set_breakpoint(machine, 0xE012, true);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_frame(machine, &why, &error));
    TEST_ASSERT_EQUAL_INT(C64_STOP_BREAKPOINT, why);
    TEST_ASSERT_EQUAL_HEX16(0xE012, state().cpu.pc);
    stop();
}

static void test_memory_code_and_state_are_copies(void) {
    C64Instruction code[3];
    uint8_t byte;

    start();
    c64_machine_write_memory(machine, C64_VIEW_CPU, 0x0000, 0x2F);
    c64_machine_write_memory(machine, C64_VIEW_CPU, 0x0001, 0x37);
    C64DebugState now = state();
    TEST_ASSERT_EQUAL_INT(C64_TARGET_RAM, now.bank.pages[0x0]);
    TEST_ASSERT_EQUAL_INT(C64_TARGET_BASIC, now.bank.pages[0xA]);
    TEST_ASSERT_EQUAL_INT(C64_TARGET_IO, now.bank.pages[0xD]);
    TEST_ASSERT_EQUAL_INT(C64_TARGET_KERNAL, now.bank.pages[0xE]);

    /* Under the KERNAL: written and read in the RAM view, while the CPU still sees the ROM. */
    c64_machine_write_memory(machine, C64_VIEW_RAM, 0xE000, 0x42);
    c64_machine_read_memory(machine, C64_VIEW_RAM, 0xE000, &byte, 1);
    TEST_ASSERT_EQUAL_HEX8(0x42, byte);
    c64_machine_read_memory(machine, C64_VIEW_CPU, 0xE000, &byte, 1);
    TEST_ASSERT_EQUAL_HEX8(0xA9, byte);

    c64_machine_write_memory(machine, C64_VIEW_CPU, 0xD020, 0x02);
    c64_machine_write_memory(machine, C64_VIEW_CPU, 0xD418, 0x0F);
    c64_machine_write_memory(machine, C64_VIEW_CPU, 0xD400, 0x34);
    c64_machine_write_memory(machine, C64_VIEW_CPU, 0xDD00, 0x08);
    c64_machine_write_memory(machine, C64_VIEW_CPU, 0xDD02, 0x3F);
    now = state();
    TEST_ASSERT_EQUAL_HEX8(0x02, now.vic.registers[0x20] & 0x0F);
    TEST_ASSERT_EQUAL_HEX8(0x0F, now.sid.mode_volume);
    TEST_ASSERT_EQUAL_HEX16(0x0034, now.sid.voices[0].frequency);
    TEST_ASSERT_EQUAL_HEX16(0xC000, now.vic.bank);
    TEST_ASSERT_TRUE(now.iec.atn);
    TEST_ASSERT_FALSE(now.iec.clock);

    c64_machine_disassemble(machine, C64_VIEW_CPU, 0xE000, code, 3);
    TEST_ASSERT_EQUAL_STRING("LDA #$05", code[0].text);
    TEST_ASSERT_EQUAL_STRING("JSR $E010", code[1].text);
    TEST_ASSERT_EQUAL_HEX16(0xE005, code[2].address);
    TEST_ASSERT_EQUAL_UINT8(3, code[2].length);
    TEST_ASSERT_TRUE(code[2].official);
    stop();
}

/* The RAM view lists the code under a ROM while the CPU view lists the ROM. */
static void test_the_ram_view_lists_the_code_under_a_rom(void) {
    C64Instruction code[2];

    start();
    c64_machine_write_memory(machine, C64_VIEW_RAM, 0xE000, 0xA2); /* LDX #$07 */
    c64_machine_write_memory(machine, C64_VIEW_RAM, 0xE001, 0x07);
    c64_machine_write_memory(machine, C64_VIEW_RAM, 0xE002, 0xEA); /* NOP */
    c64_machine_disassemble(machine, C64_VIEW_RAM, 0xE000, code, 2);
    TEST_ASSERT_EQUAL_STRING("LDX #$07", code[0].text);
    TEST_ASSERT_EQUAL_HEX8(0xA2, code[0].bytes[0]);
    TEST_ASSERT_EQUAL_STRING("NOP", code[1].text);
    TEST_ASSERT_EQUAL_HEX16(0xE002, code[1].address);
    c64_machine_disassemble(machine, C64_VIEW_CPU, 0xE000, code, 2);
    TEST_ASSERT_EQUAL_STRING("LDA #$05", code[0].text); /* the ROM, as the CPU sees it */
    c64_machine_disassemble(NULL, C64_VIEW_RAM, 0xE000, code, 2);
    stop();
}

static void test_trace_keeps_the_latest_cycles(void) {
    static C64CycleTrace trace[C64_TRACE_CAPACITY];

    start();
    TEST_ASSERT_EQUAL_UINT(0, c64_machine_read_trace(machine, trace, 4));
    c64_machine_set_debug_capture(machine, C64_CAPTURE_TRACE);
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(machine, 3, &error));
    TEST_ASSERT_EQUAL_UINT(3, c64_machine_read_trace(machine, trace, 10));
    TEST_ASSERT_EQUAL_INT(C64_RESULT_OK,
                          c64_machine_run_cycles(machine, C64_TRACE_CAPACITY + 7, &error));
    TEST_ASSERT_EQUAL_UINT(C64_TRACE_CAPACITY,
                           c64_machine_read_trace(machine, trace, C64_TRACE_CAPACITY));
    TEST_ASSERT_EQUAL_UINT64(10, trace[0].cycle);
    TEST_ASSERT_EQUAL_UINT64(C64_TRACE_CAPACITY + 9, trace[C64_TRACE_CAPACITY - 1].cycle);
    TEST_ASSERT_EQUAL_UINT(2, c64_machine_read_trace(machine, trace, 2));
    TEST_ASSERT_EQUAL_UINT64(C64_TRACE_CAPACITY + 8, trace[0].cycle);
    stop();
}

/* The overlay changes what is shown, never what the machine does. */
static void test_overlay_tints_published_frames(void) {
    static uint8_t picture[2][C64_FRAME_MAX_BYTES];

    for (unsigned overlay = 0; overlay < 2; overlay++) {
        C64FrameExchange* frames = NULL;
        C64VideoFrame frame;

        TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_frames_create(&frames, &error));
        start();
        c64_machine_set_frame_exchange(machine, frames);
        c64_machine_set_debug_capture(machine, overlay != 0 ? C64_CAPTURE_OVERLAY : 0);
        TEST_ASSERT_EQUAL_INT(C64_RESULT_OK, c64_machine_run_cycles(machine, 3 * 63 * 312, &error));
        TEST_ASSERT_TRUE(c64_frames_acquire(frames, &frame));
        memcpy(picture[overlay], frame.pixels, (size_t)frame.stride * frame.height);
        c64_frames_release(frames);
        stop();
        c64_frames_destroy(frames);
    }
    /* The program stores to memory in its loop, so some cycles are tinted and most are not. */
    TEST_ASSERT_NOT_EQUAL(0, memcmp(picture[0], picture[1], sizeof picture[0]));
}

void run_debug_tests(void) {
    RUN_TEST(test_jump_sets_where_the_cpu_goes_next);
    RUN_TEST(test_step_out_runs_to_the_caller);
    RUN_TEST(test_registers_can_be_set_at_any_time);
    RUN_TEST(test_a_condition_decides_whether_a_breakpoint_stops);
    RUN_TEST(test_events_stop_at_handlers_and_a_raster_line);
    RUN_TEST(test_step_runs_one_instruction);
    RUN_TEST(test_breakpoints_stop_on_arrival_and_resume);
    RUN_TEST(test_step_over_stops_after_the_subroutine);
    RUN_TEST(test_run_to_stops_on_arrival_at_any_depth);
    RUN_TEST(test_watchpoints_stop_after_the_instruction);
    RUN_TEST(test_run_frame_runs_to_the_end_of_a_frame);
    RUN_TEST(test_memory_code_and_state_are_copies);
    RUN_TEST(test_the_ram_view_lists_the_code_under_a_rom);
    RUN_TEST(test_trace_keeps_the_latest_cycles);
    RUN_TEST(test_overlay_tints_published_frames);
}
