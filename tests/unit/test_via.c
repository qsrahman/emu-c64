/* The VIA on its own. A write happens between two ticks, as the CPU's does in the drive. */
#include <string.h>

#include "io/via.h"
#include "suites.h"
#include "unity.h"

enum { T1CL = 4, T1CH = 5, T1LL = 6, T1LH = 7, T2CL = 8, T2CH = 9 };
enum { ACR = 11, PCR = 12, IFR = 13, IER = 14, ORA = 1, ORB = 0, DDRB = 2, DDRA = 3, ORA_NH = 15 };

static C64Via via;

static void start(void) {
    memset(&via, 0, sizeof via);
    via.in_a = via.in_b = 0xFF;
    via.ca1 = via.ca2 = via.cb1 = via.cb2 = true;
    c64_via_reset(&via);
}

static void ticks(unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        c64_via_tick(&via);
    }
}

static C64Byte flags(void) {
    return c64_via_peek(&via, IFR);
}

static void test_one_shot_sets_its_flag_n_plus_two_cycles_after_the_write(void) {
    start();
    c64_via_write(&via, T1LL, 10);
    c64_via_write(&via, T1CH, 0);
    ticks(11);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
    ticks(1);
    TEST_ASSERT_EQUAL_HEX8(0x40, flags()); /* only the T1 flag, and no interrupt enabled */
    /* A one-shot does not fire again, and reading the low counter byte clears the flag. */
    (void)c64_via_read(&via, T1CL);
    ticks(100000);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
}

static void test_interrupt_needs_the_flag_and_its_enable_bit(void) {
    start();
    c64_via_write(&via, T1LL, 3);
    c64_via_write(&via, T1CH, 0);
    ticks(5);
    TEST_ASSERT_FALSE(c64_via_irq(&via));
    c64_via_write(&via, IER, 0xC0);
    TEST_ASSERT_TRUE(c64_via_irq(&via));
    TEST_ASSERT_EQUAL_HEX8(0xC0, flags()); /* bit 7 reads as "an interrupt is asserted" */
    TEST_ASSERT_EQUAL_HEX8(0xC0, c64_via_peek(&via, IER));
    c64_via_write(&via, IFR, 0x40);
    TEST_ASSERT_FALSE(c64_via_irq(&via));
    c64_via_write(&via, IER, 0x40); /* bit 7 clear: the bits written are disabled */
    TEST_ASSERT_EQUAL_HEX8(0x80, c64_via_peek(&via, IER));
}

static void test_free_running_timer_has_a_period_of_n_plus_two(void) {
    start();
    c64_via_write(&via, ACR, 0x40);
    c64_via_write(&via, T1LL, 8);
    c64_via_write(&via, T1CH, 0);
    unsigned previous = 0;
    unsigned period = 0;
    for (unsigned i = 1; i <= 60; i++) {
        c64_via_tick(&via);
        if (flags() & 0x40u) {
            (void)c64_via_read(&via, T1CL);
            if (previous != 0) {
                period = i - previous;
                break;
            }
            previous = i;
        }
    }
    TEST_ASSERT_EQUAL_UINT(10, previous); /* the first is N+2 after the write */
    TEST_ASSERT_EQUAL_UINT(10, period);
}

static void test_writing_the_latch_high_byte_clears_the_flag_but_does_not_start(void) {
    start();
    c64_via_write(&via, T1LL, 2);
    c64_via_write(&via, T1CH, 0);
    ticks(4);
    TEST_ASSERT_EQUAL_HEX8(0x40, flags());
    c64_via_write(&via, T1LH, 5);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
    TEST_ASSERT_EQUAL_HEX8(0x05, c64_via_peek(&via, T1LH));
}

static void test_pb7_follows_the_timer(void) {
    start();
    c64_via_write(&via, DDRB, 0x80);
    c64_via_write(&via, ACR, 0x80); /* one-shot with the PB7 output */
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_via_pins_b(&via));
    c64_via_write(&via, T1LL, 4);
    c64_via_write(&via, T1CH, 0);
    TEST_ASSERT_EQUAL_HEX8(0x7F, c64_via_pins_b(&via)); /* low while it counts */
    ticks(6);
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_via_pins_b(&via));

    start();
    c64_via_write(&via, ACR, 0xC0); /* free-running toggles it */
    c64_via_write(&via, T1LL, 4);
    c64_via_write(&via, T1CH, 0);
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_via_pins_b(&via) & 0x80);
    ticks(6);
    TEST_ASSERT_EQUAL_HEX8(0x80, c64_via_pins_b(&via) & 0x80);
    ticks(6);
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_via_pins_b(&via) & 0x80);
}

/* What the VICE drive tests (viavarious) measure on a 1541. */
static void test_a_fired_one_shot_is_not_rearmed_by_free_running_mode(void) {
    start();
    c64_via_write(&via, T1LL, 2);
    c64_via_write(&via, T1CH, 0);
    ticks(5);
    (void)c64_via_read(&via, T1CL);
    c64_via_write(&via, ACR, 0x40);
    ticks(100);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
}

static void test_the_timer_shows_on_pb7_of_an_input_and_starts_high(void) {
    start();
    c64_via_write(&via, T1LL, 2);
    c64_via_write(&via, T1CH, 0); /* before the output is enabled */
    via.in_b = 0x00;
    c64_via_write(&via, ACR, 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x80, c64_via_peek(&via, ORB) & 0x80);
    ticks(5);
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_via_peek(&via, ORB) & 0x80); /* it inverts when it fires */
}

static void test_timer_2_reloads_its_low_byte_as_the_shift_clock(void) {
    start();
    c64_via_write(&via, ACR, 0x10); /* shift out, free-running on T2 */
    c64_via_write(&via, T2CL, 4);
    c64_via_write(&via, T2CH, 1);
    ticks(11); /* 0x0104 down to 0x00FF, a reload, and 0x0004 to 0xFFFF */
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
    ticks(1);
    TEST_ASSERT_EQUAL_HEX8(0x20, flags());
}

static void test_timer_2_counts_cycles_once(void) {
    start();
    c64_via_write(&via, T2CL, 6);
    c64_via_write(&via, T2CH, 0);
    ticks(7);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
    ticks(1);
    TEST_ASSERT_EQUAL_HEX8(0x20, flags());
    (void)c64_via_read(&via, T2CL);
    ticks(70000);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
}

static void test_timer_2_can_count_falling_edges_on_pb6(void) {
    start();
    c64_via_write(&via, ACR, 0x20);
    c64_via_write(&via, T2CL, 2);
    c64_via_write(&via, T2CH, 0);
    ticks(50); /* time passing counts nothing */
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
    for (unsigned pulse = 0; pulse < 3; pulse++) {
        via.in_b = 0xBF;
        ticks(1);
        via.in_b = 0xFF;
        ticks(1);
        TEST_ASSERT_EQUAL_HEX8(pulse < 2 ? 0x00 : 0x20, flags());
    }
}

static void test_ports_read_outputs_from_the_latch_and_inputs_from_the_pins(void) {
    start();
    via.in_b = 0xA5;
    c64_via_write(&via, DDRB, 0x0F);
    c64_via_write(&via, ORB, 0x3C);
    TEST_ASSERT_EQUAL_HEX8(0xAC, c64_via_read(&via, ORB)); /* A_ from the pins, _C from the latch */
    TEST_ASSERT_EQUAL_HEX8(0xFC, c64_via_pins_b(&via));    /* inputs float high */
    via.in_a = 0x12;
    c64_via_write(&via, DDRA, 0xFF);
    c64_via_write(&via, ORA_NH, 0x99);
    TEST_ASSERT_EQUAL_HEX8(0x12, c64_via_read(&via, ORA)); /* port A always reads the pins */
    TEST_ASSERT_EQUAL_HEX8(0x99, c64_via_pins_a(&via));
}

static void test_ca1_edge_follows_pcr_and_a_port_read_clears_the_flag(void) {
    start();
    c64_via_set_ca1(&via, false); /* PCR bit 0 is 0: the falling edge is the active one */
    TEST_ASSERT_EQUAL_HEX8(0x02, flags());
    (void)c64_via_read(&via, ORA);
    c64_via_set_ca1(&via, true);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags()); /* rising is not */
    c64_via_write(&via, PCR, 0x01);
    c64_via_set_ca1(&via, false);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
    c64_via_set_ca1(&via, true);
    TEST_ASSERT_EQUAL_HEX8(0x02, flags());
    (void)c64_via_read(&via, ORA_NH); /* the no-handshake register leaves it */
    TEST_ASSERT_EQUAL_HEX8(0x02, flags());
    (void)c64_via_read(&via, ORA);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
}

static void test_cb1_edge_flag_clears_on_a_port_b_access(void) {
    start();
    c64_via_set_cb1(&via, false);
    TEST_ASSERT_EQUAL_HEX8(0x10, flags());
    c64_via_write(&via, ORB, 0);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());
}

static void test_an_independent_ca2_flag_survives_a_port_access(void) {
    start();
    c64_via_write(&via, PCR, 0x04); /* CA2 input, rising edge, flag cleared by a port access */
    c64_via_set_ca2(&via, false);
    c64_via_set_ca2(&via, true);
    TEST_ASSERT_EQUAL_HEX8(0x01, flags());
    (void)c64_via_read(&via, ORA);
    TEST_ASSERT_EQUAL_HEX8(0x00, flags());

    c64_via_write(&via, PCR, 0x06); /* independent */
    c64_via_set_ca2(&via, false);
    c64_via_set_ca2(&via, true);
    TEST_ASSERT_EQUAL_HEX8(0x01, flags());
    (void)c64_via_read(&via, ORA);
    TEST_ASSERT_EQUAL_HEX8(0x01, flags());
}

static void test_ca2_output_modes(void) {
    start();
    TEST_ASSERT_TRUE(c64_via_ca2_pin(&via)); /* an input floats high */
    c64_via_write(&via, PCR, 0x0C);
    TEST_ASSERT_FALSE(c64_via_ca2_pin(&via)); /* manual low */
    c64_via_write(&via, PCR, 0x0E);
    TEST_ASSERT_TRUE(c64_via_ca2_pin(&via)); /* manual high */

    c64_via_write(&via, PCR, 0x08 | 0x01); /* handshake, CA1 rising */
    TEST_ASSERT_TRUE(c64_via_ca2_pin(&via));
    (void)c64_via_read(&via, ORA);
    TEST_ASSERT_FALSE(c64_via_ca2_pin(&via)); /* low after a port access */
    c64_via_set_ca1(&via, false);
    TEST_ASSERT_FALSE(c64_via_ca2_pin(&via));
    c64_via_set_ca1(&via, true);
    TEST_ASSERT_TRUE(c64_via_ca2_pin(&via)); /* high again on the active edge */

    c64_via_write(&via, PCR, 0x0A); /* pulse: low for a cycle */
    (void)c64_via_read(&via, ORA);
    TEST_ASSERT_FALSE(c64_via_ca2_pin(&via));
    ticks(1);
    TEST_ASSERT_TRUE(c64_via_ca2_pin(&via));
}

static void test_cb2_manual_output(void) {
    start();
    c64_via_write(&via, PCR, 0xC0);
    TEST_ASSERT_FALSE(c64_via_cb2_pin(&via));
    c64_via_write(&via, PCR, 0xE0);
    TEST_ASSERT_TRUE(c64_via_cb2_pin(&via));
}

static void test_input_latching_holds_the_value_from_the_active_edge(void) {
    start();
    c64_via_write(&via, ACR, 0x01);
    c64_via_write(&via, PCR, 0x01);
    via.in_a = 0x3C;
    c64_via_set_ca1(&via, false);
    c64_via_set_ca1(&via, true);
    via.in_a = 0xFF;
    TEST_ASSERT_EQUAL_HEX8(0x3C, c64_via_read(&via, ORA_NH));
}

static void test_state_round_trips_and_a_bad_flag_byte_is_refused(void) {
    start();
    c64_via_write(&via, ACR, 0x40);
    c64_via_write(&via, T1LL, 20);
    c64_via_write(&via, T1CH, 0);
    c64_via_write(&via, IER, 0xC0);
    ticks(7);

    uint8_t bytes[128];
    C64StateWriter writer;
    c64_state_writer_init(&writer, bytes, sizeof bytes);
    c64_via_save_state(&via, &writer);
    TEST_ASSERT_FALSE(writer.overflow);

    C64Via copy = via;
    for (unsigned i = 0; i < 30; i++) {
        c64_via_tick(&copy); /* so loading has something to undo */
    }
    TEST_ASSERT_NOT_EQUAL_UINT(via.t1_counter, copy.t1_counter);
    C64StateReader reader;
    c64_state_reader_init(&reader, bytes, writer.size);
    TEST_ASSERT_TRUE(c64_via_load_state(&copy, &reader));
    TEST_ASSERT_TRUE(c64_state_reader_done(&reader));
    TEST_ASSERT_EQUAL_MEMORY(&via, &copy, sizeof via);

    bytes[14] = 0xFF; /* the flag register has no bit 7 */
    c64_state_reader_init(&reader, bytes, writer.size);
    TEST_ASSERT_FALSE(c64_via_load_state(&copy, &reader));
}

void run_via_tests(void) {
    RUN_TEST(test_one_shot_sets_its_flag_n_plus_two_cycles_after_the_write);
    RUN_TEST(test_interrupt_needs_the_flag_and_its_enable_bit);
    RUN_TEST(test_free_running_timer_has_a_period_of_n_plus_two);
    RUN_TEST(test_writing_the_latch_high_byte_clears_the_flag_but_does_not_start);
    RUN_TEST(test_pb7_follows_the_timer);
    RUN_TEST(test_a_fired_one_shot_is_not_rearmed_by_free_running_mode);
    RUN_TEST(test_the_timer_shows_on_pb7_of_an_input_and_starts_high);
    RUN_TEST(test_timer_2_reloads_its_low_byte_as_the_shift_clock);
    RUN_TEST(test_timer_2_counts_cycles_once);
    RUN_TEST(test_timer_2_can_count_falling_edges_on_pb6);
    RUN_TEST(test_ports_read_outputs_from_the_latch_and_inputs_from_the_pins);
    RUN_TEST(test_ca1_edge_follows_pcr_and_a_port_read_clears_the_flag);
    RUN_TEST(test_cb1_edge_flag_clears_on_a_port_b_access);
    RUN_TEST(test_an_independent_ca2_flag_survives_a_port_access);
    RUN_TEST(test_ca2_output_modes);
    RUN_TEST(test_cb2_manual_output);
    RUN_TEST(test_input_latching_holds_the_value_from_the_active_edge);
    RUN_TEST(test_state_round_trips_and_a_bad_flag_byte_is_refused);
}
