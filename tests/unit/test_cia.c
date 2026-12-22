/* The CIA on its own. A write happens between two ticks, as the CPU's does in the machine. */
#include "io/cia.h"
#include "suites.h"
#include "unity.h"

static C64Cia cia;

static void start(void) {
    c64_cia_init(&cia, 100);
}

static void ticks(unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        c64_cia_tick(&cia);
    }
}

static C64Byte read(unsigned reg) {
    return c64_cia_read(&cia, reg, 0xFF, 0xFF);
}

static void write(unsigned reg, unsigned value) {
    c64_cia_write(&cia, reg, (C64Byte)value);
}

static unsigned timer_a(void) {
    return c64_cia_peek(&cia, 4, 0, 0) | ((unsigned)c64_cia_peek(&cia, 5, 0, 0) << 8);
}

static void load_a(unsigned latch) {
    write(4, latch & 0xFF);
    write(5, latch >> 8); /* stopped, so this also loads the counter */
    ticks(2);
}

static void test_started_timer_counts_after_two_cycles(void) {
    start();
    load_a(10);
    TEST_ASSERT_EQUAL_UINT(10, timer_a());
    write(14, 0x01);
    ticks(2);
    TEST_ASSERT_EQUAL_UINT(10, timer_a());
    ticks(1);
    TEST_ASSERT_EQUAL_UINT(9, timer_a());
    ticks(1);
    TEST_ASSERT_EQUAL_UINT(8, timer_a());
}

static void test_period_is_latch_plus_one_and_irq_follows_the_flag(void) {
    start();
    load_a(5);
    write(13, 0x81); /* enable the timer A interrupt */
    write(14, 0x01);
    unsigned first = 0;
    unsigned second = 0;
    for (unsigned i = 1; i <= 40; i++) {
        c64_cia_tick(&cia);
        if (cia.a.pulse && first == 0) {
            first = i;
            TEST_ASSERT_FALSE(cia.irq); /* the line falls a cycle later */
            TEST_ASSERT_EQUAL_HEX8(0x01, c64_cia_peek(&cia, 13, 0, 0));
            c64_cia_tick(&cia);
            i++;
            TEST_ASSERT_TRUE(cia.irq);
            TEST_ASSERT_EQUAL_HEX8(0x81, read(13));
            TEST_ASSERT_FALSE(cia.irq); /* reading acknowledges */
            TEST_ASSERT_EQUAL_HEX8(0x00, read(13));
        } else if (cia.a.pulse && second == 0) {
            second = i;
        }
    }
    TEST_ASSERT_EQUAL_UINT(6, second - first);
}

static void test_oneshot_stops_after_one_underflow(void) {
    start();
    load_a(3);
    write(14, 0x09);
    ticks(20);
    TEST_ASSERT_EQUAL_HEX8(0x01, read(13) & 0x01);
    TEST_ASSERT_EQUAL_HEX8(0x08, read(14)); /* the start bit cleared itself */
    TEST_ASSERT_EQUAL_UINT(3, timer_a());
    ticks(20);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13));
}

static void test_force_load_and_stop(void) {
    start();
    load_a(100);
    write(14, 0x01);
    ticks(12);
    write(14, 0x11); /* reload while running */
    ticks(2);
    TEST_ASSERT_EQUAL_UINT(100, timer_a());
    TEST_ASSERT_EQUAL_HEX8(0x01, read(14));
    write(14, 0x00);
    ticks(3);
    const unsigned stopped = timer_a();
    ticks(10);
    TEST_ASSERT_EQUAL_UINT(stopped, timer_a());
}

static void test_timer_b_counts_timer_a(void) {
    start();
    load_a(9);
    write(6, 2);
    write(7, 0);
    ticks(2);
    write(15, 0x41); /* count timer A underflows */
    write(14, 0x01);
    ticks(10 * 3 + 5);
    TEST_ASSERT_EQUAL_HEX8(0x03, read(13) & 0x03);
}

static void test_ports(void) {
    start();
    write(2, 0x0F);
    write(0, 0x05);
    TEST_ASSERT_EQUAL_HEX8(0xF5, c64_cia_output_a(&cia));
    TEST_ASSERT_EQUAL_HEX8(0x35, c64_cia_read(&cia, 0, 0x35, 0xFF));
    TEST_ASSERT_EQUAL_HEX8(0x0F, read(2));
    write(14, 0x07); /* timer A toggles port B bit 6 */
    TEST_ASSERT_EQUAL_HEX8(0xFF, c64_cia_output_b(&cia));
}

static void test_time_of_day_and_alarm(void) {
    start();
    write(14, 0x80); /* 50 Hz: five ticks to a tenth */
    write(11, 0x11);
    write(10, 0x59);
    write(9, 0x59);
    write(15, 0x80); /* set the alarm */
    write(11, 0x92);
    write(10, 0x00);
    write(9, 0x00);
    write(8, 0x00);
    write(15, 0x00);
    write(13, 0x84);
    ticks(2000);
    TEST_ASSERT_EQUAL_HEX8(0x11, read(11)); /* stopped until the tenths are written */
    (void)read(8);
    write(8, 0x09);
    ticks(502);                             /* the tenth, then a cycle for the interrupt line */
    TEST_ASSERT_EQUAL_HEX8(0x92, read(11)); /* 11:59:59.9 AM becomes 12:00:00.0 PM */
    TEST_ASSERT_TRUE(cia.irq);
    ticks(1000);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(8)); /* reading the hours froze the rest */
    TEST_ASSERT_EQUAL_HEX8(0x02, read(8));
}

static void test_serial_output_finishes_after_sixteen_underflows(void) {
    start();
    load_a(3);
    write(14, 0x41);
    write(12, 0xAA);
    ticks(4 * 15);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13) & 0x08);
    ticks(4 * 2);
    TEST_ASSERT_EQUAL_HEX8(0x08, read(13) & 0x08);
}

static void test_time_of_day_digits_that_are_not_bcd(void) {
    start();
    write(14, 0x80);
    write(11, 0x09);
    write(10, 0x59);
    write(9, 0x59);
    write(8, 0x09);
    ticks(500);
    TEST_ASSERT_EQUAL_HEX8(0x10, read(11));
    (void)read(8);
    write(9, 0x0F); /* a low digit of 15 wraps without a carry */
    write(8, 0x09);
    ticks(500);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(9));
}

static void test_writing_twelve_flips_am_and_pm(void) {
    start();
    write(11, 0x12);
    TEST_ASSERT_EQUAL_HEX8(0x92, read(11));
    (void)read(8); /* reading the hours froze them */
    write(11, 0x92);
    TEST_ASSERT_EQUAL_HEX8(0x12, read(11));
}

static void test_writing_the_time_to_the_alarm_raises_it_once(void) {
    start(); /* 1:00:00.0, alarm at 0:00:00.0 */
    write(11, 0x00);
    ticks(1);
    TEST_ASSERT_EQUAL_HEX8(0x04, read(13) & 0x04);
    write(11, 0x00); /* still equal */
    ticks(1);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13) & 0x04);
}

static void test_serial_byte_written_while_shifting_follows_without_a_gap(void) {
    start();
    load_a(3);
    write(14, 0x41);
    write(12, 0xAA);
    ticks(4 * 2);
    write(12, 0x55);
    ticks(4 * 15);
    TEST_ASSERT_EQUAL_HEX8(0x08, read(13) & 0x08);
    ticks(4 * 14);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13) & 0x08);
    ticks(4 * 3);
    TEST_ASSERT_EQUAL_HEX8(0x08, read(13) & 0x08);
}

static void test_serial_byte_written_after_the_flag_follows_the_last_half_cycle(void) {
    start();
    load_a(19); /* 20 cycles an underflow, so the writes fall well between two */
    write(14, 0x41);
    write(12, 0xAA);
    ticks(20 * 15 + 10); /* past the fifteenth, which raises the flag */
    TEST_ASSERT_EQUAL_HEX8(0x08, read(13) & 0x08);
    write(12, 0x55);
    ticks(20 * 15);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13) & 0x08);
    ticks(20);
    TEST_ASSERT_EQUAL_HEX8(0x08, read(13) & 0x08);
}

/* CNT cannot follow underflows in back-to-back cycles, so a latch of zero never ends a byte. */
static void test_serial_clock_from_a_latch_of_zero_stops(void) {
    start();
    load_a(0);
    write(14, 0x41);
    write(12, 0xAA);
    ticks(1000);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13) & 0x08);
}

static void test_turning_the_serial_port_around_in_mid_byte_raises_the_flag(void) {
    start();
    load_a(19);
    write(14, 0x41);
    write(12, 0xAA);
    ticks(20 * 6);
    TEST_ASSERT_EQUAL_HEX8(0x00, read(13) & 0x08);
    write(14, 0x01);
    ticks(8);
    TEST_ASSERT_EQUAL_HEX8(0x08, read(13) & 0x08);
}

static void test_latch_written_in_the_cycle_of_a_reload_reaches_the_counter(void) {
    start();
    load_a(0);
    write(14, 0x11);
    ticks(5); /* a latch of zero reloads in every cycle */
    write(4, 0x14);
    TEST_ASSERT_EQUAL_UINT(0x14, timer_a());
}

static void test_reading_the_flags_loses_a_timer_b_flag_but_not_its_interrupt(void) {
    start();
    write(6, 3);
    write(7, 0);
    ticks(2);
    write(13, 0x82);
    write(15, 0x01);
    while (cia.b.counter != 1) {
        c64_cia_tick(&cia);
    }
    (void)read(13); /* the underflow is in the next cycle */
    ticks(2);
    TEST_ASSERT_EQUAL_HEX8(0x00, c64_cia_peek(&cia, 13, 0, 0) & 0x02);
    TEST_ASSERT_TRUE(cia.irq);
}

void run_cia_tests(void) {
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_started_timer_counts_after_two_cycles);
    RUN_TEST(test_period_is_latch_plus_one_and_irq_follows_the_flag);
    RUN_TEST(test_oneshot_stops_after_one_underflow);
    RUN_TEST(test_force_load_and_stop);
    RUN_TEST(test_timer_b_counts_timer_a);
    RUN_TEST(test_ports);
    RUN_TEST(test_time_of_day_and_alarm);
    RUN_TEST(test_serial_output_finishes_after_sixteen_underflows);
    RUN_TEST(test_time_of_day_digits_that_are_not_bcd);
    RUN_TEST(test_writing_twelve_flips_am_and_pm);
    RUN_TEST(test_writing_the_time_to_the_alarm_raises_it_once);
    RUN_TEST(test_serial_byte_written_while_shifting_follows_without_a_gap);
    RUN_TEST(test_serial_byte_written_after_the_flag_follows_the_last_half_cycle);
    RUN_TEST(test_serial_clock_from_a_latch_of_zero_stops);
    RUN_TEST(test_turning_the_serial_port_around_in_mid_byte_raises_the_flag);
    RUN_TEST(test_latch_written_in_the_cycle_of_a_reload_reaches_the_counter);
    RUN_TEST(test_reading_the_flags_loses_a_timer_b_flag_but_not_its_interrupt);
}
