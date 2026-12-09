/**
 * @file    test_fault_manager.c
 * @brief   Unit tests: fault latching, recovery and history (FR-05, FR-09.2; TC-11, TC-19, TC-22).
 */
#include "unity.h"
#include "fault_manager.h"

static fault_mgr_t fm;

void setUp(void)    { fault_mgr_init(&fm); }
void tearDown(void) {}

void test_init_has_no_faults(void)
{
    TEST_ASSERT_FALSE(fault_mgr_any_cause(&fm));
    TEST_ASSERT_FALSE(fault_mgr_any_latched(&fm));
    TEST_ASSERT_EQUAL(FAULT_NONE, fault_mgr_active_code(&fm));
    TEST_ASSERT_EQUAL_UINT32(0, fault_mgr_history_count(&fm));
}

void test_rising_cause_latches_and_logs_once(void)
{
    fault_mgr_set_cause(&fm, FAULT_OVERCURRENT, true, 100);
    fault_mgr_set_cause(&fm, FAULT_OVERCURRENT, true, 110); /* still present: no new event */
    TEST_ASSERT_TRUE(fault_mgr_any_latched(&fm));
    TEST_ASSERT_EQUAL(FAULT_OVERCURRENT, fault_mgr_active_code(&fm));
    TEST_ASSERT_EQUAL_UINT32(1, fm.fault_count);
    TEST_ASSERT_EQUAL_UINT32(1, fault_mgr_history_count(&fm));

    fault_record_t r;
    TEST_ASSERT_TRUE(fault_mgr_history_get(&fm, 0, &r));
    TEST_ASSERT_EQUAL(FAULT_OVERCURRENT, r.code);
    TEST_ASSERT_EQUAL(FAULT_EVT_RAISED, r.type);
    TEST_ASSERT_EQUAL_UINT32(100, r.uptime_ms);
}

void test_latch_persists_after_cause_goes_away(void)
{
    fault_mgr_set_cause(&fm, FAULT_OVERVOLTAGE, true, 1);
    fault_mgr_set_cause(&fm, FAULT_OVERVOLTAGE, false, 2);
    TEST_ASSERT_FALSE(fault_mgr_any_cause(&fm));
    TEST_ASSERT_TRUE(fault_mgr_any_latched(&fm));
}

void test_TC11_clear_rejected_while_any_cause_present(void)
{
    fault_mgr_set_cause(&fm, FAULT_EMERGENCY_STOP, true, 1);
    TEST_ASSERT_FALSE(fault_mgr_clear(&fm, 2));
    TEST_ASSERT_TRUE(fault_mgr_any_latched(&fm));

    fault_mgr_set_cause(&fm, FAULT_EMERGENCY_STOP, false, 3);
    TEST_ASSERT_TRUE(fault_mgr_clear(&fm, 4));
    TEST_ASSERT_FALSE(fault_mgr_any_latched(&fm));
    TEST_ASSERT_EQUAL(FAULT_NONE, fault_mgr_active_code(&fm));

    fault_record_t r;
    TEST_ASSERT_TRUE(fault_mgr_history_get(&fm, 1, &r));
    TEST_ASSERT_EQUAL(FAULT_EVT_CLEARED, r.type);
    TEST_ASSERT_EQUAL(FAULT_EMERGENCY_STOP, r.code);
}

void test_clear_blocked_by_a_different_still_present_cause(void)
{
    fault_mgr_set_cause(&fm, FAULT_OVERCURRENT, true, 1);
    fault_mgr_set_cause(&fm, FAULT_OVERCURRENT, false, 2);
    fault_mgr_set_cause(&fm, FAULT_OVERTEMP, true, 3);
    TEST_ASSERT_FALSE(fault_mgr_clear(&fm, 4));
}

void test_active_code_is_lowest_latched(void)
{
    fault_mgr_set_cause(&fm, FAULT_INTERNAL, true, 1);
    fault_mgr_set_cause(&fm, FAULT_OVERTEMP, true, 2);
    TEST_ASSERT_EQUAL(FAULT_OVERTEMP, fault_mgr_active_code(&fm));
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(2) | FAULT_BIT(7), fault_mgr_latched(&fm));
}

void test_latch_without_cause_is_clearable(void)
{
    fault_mgr_latch(&fm, FAULT_CONFIG_CRC, 0);
    TEST_ASSERT_TRUE(fault_mgr_any_latched(&fm));
    TEST_ASSERT_FALSE(fault_mgr_any_cause(&fm));
    TEST_ASSERT_TRUE(fault_mgr_clear(&fm, 1));
}

void test_log_does_not_latch(void)
{
    fault_mgr_log(&fm, FAULT_CONFIG_CRC, 5);
    TEST_ASSERT_FALSE(fault_mgr_any_latched(&fm));
    TEST_ASSERT_EQUAL_UINT32(0, fm.fault_count);
    fault_record_t r;
    TEST_ASSERT_TRUE(fault_mgr_history_get(&fm, 0, &r));
    TEST_ASSERT_EQUAL(FAULT_EVT_LOGGED, r.type);
}

void test_invalid_codes_ignored(void)
{
    fault_mgr_set_cause(&fm, FAULT_NONE, true, 1);
    fault_mgr_set_cause(&fm, (fault_code_t)8, true, 1);
    fault_mgr_set_cause(&fm, (fault_code_t)15, true, 1);
    fault_mgr_latch(&fm, (fault_code_t)99, 1);
    fault_mgr_log(&fm, (fault_code_t)-1, 1);
    TEST_ASSERT_FALSE(fault_mgr_any_latched(&fm));
    TEST_ASSERT_FALSE(fault_mgr_any_cause(&fm));
    TEST_ASSERT_EQUAL_UINT32(0, fault_mgr_history_count(&fm));
}

void test_TC19_history_overflow_keeps_newest_in_order(void)
{
    const uint32_t n = FAULT_HISTORY_LEN * 3u + 5u;
    for (uint32_t i = 0; i < n; i++) {
        fault_mgr_log(&fm, (fault_code_t)(1u + i % 7u), i);
    }
    TEST_ASSERT_EQUAL_UINT32(FAULT_HISTORY_LEN, fault_mgr_history_count(&fm));
    TEST_ASSERT_EQUAL_UINT32(n, fm.history_total);
    for (uint32_t i = 0; i < FAULT_HISTORY_LEN; i++) {
        fault_record_t r;
        TEST_ASSERT_TRUE(fault_mgr_history_get(&fm, i, &r));
        const uint32_t expect_t = n - FAULT_HISTORY_LEN + i; /* oldest held first */
        TEST_ASSERT_EQUAL_UINT32(expect_t, r.uptime_ms);
        TEST_ASSERT_EQUAL(1u + expect_t % 7u, r.code);
    }
    fault_record_t r;
    TEST_ASSERT_FALSE(fault_mgr_history_get(&fm, FAULT_HISTORY_LEN, &r));
    TEST_ASSERT_FALSE(fault_mgr_history_get(&fm, 0, NULL));
}

void test_history_total_counter_wrap_is_safe(void)
{
    /* Fill the ring, then force the 32-bit statistic counter to wrap. The held history
     * must stay complete and ordered (it must not depend on history_total). */
    for (uint32_t i = 0; i < FAULT_HISTORY_LEN; i++) {
        fault_mgr_log(&fm, FAULT_OVERCURRENT, i);
    }
    fm.history_total = 0xFFFFFFFFu - 3u;
    for (uint32_t i = 0; i < 8u; i++) {
        fault_mgr_log(&fm, FAULT_INTERNAL, 1000u + i);
    }
    TEST_ASSERT_EQUAL_UINT32(4u, fm.history_total); /* wrapped */
    TEST_ASSERT_EQUAL_UINT32(FAULT_HISTORY_LEN, fault_mgr_history_count(&fm));
    fault_record_t r;
    TEST_ASSERT_TRUE(fault_mgr_history_get(&fm, 0u, &r));
    TEST_ASSERT_EQUAL_UINT32(8u, r.uptime_ms);       /* oldest surviving original */
    TEST_ASSERT_TRUE(fault_mgr_history_get(&fm, FAULT_HISTORY_LEN - 1u, &r));
    TEST_ASSERT_EQUAL_UINT32(1007u, r.uptime_ms);    /* newest */
}

void test_TC22_repeated_fault_cycles_keep_consistent_state(void)
{
    for (uint32_t i = 0; i < 1000u; i++) {
        fault_code_t c = (fault_code_t)(1u + i % 7u);
        fault_mgr_set_cause(&fm, c, true, i);
        TEST_ASSERT_FALSE(fault_mgr_clear(&fm, i));
        fault_mgr_set_cause(&fm, c, false, i);
        TEST_ASSERT_TRUE(fault_mgr_clear(&fm, i));
        TEST_ASSERT_FALSE(fault_mgr_any_latched(&fm));
    }
    TEST_ASSERT_EQUAL_UINT32(1000u, fm.fault_count);
    TEST_ASSERT_EQUAL_UINT32(2000u, fm.history_total);
    TEST_ASSERT_EQUAL_UINT32(FAULT_HISTORY_LEN, fault_mgr_history_count(&fm));
}

void test_null_manager_fails_safe(void)
{
    fault_mgr_init(NULL);
    fault_mgr_set_cause(NULL, FAULT_OVERCURRENT, true, 0);
    TEST_ASSERT_TRUE(fault_mgr_any_cause(NULL));
    TEST_ASSERT_TRUE(fault_mgr_any_latched(NULL));
    TEST_ASSERT_FALSE(fault_mgr_clear(NULL, 0));
    TEST_ASSERT_EQUAL_UINT32(0, fault_mgr_history_count(NULL));
}

void test_fault_names(void)
{
    TEST_ASSERT_EQUAL_STRING("OVERCURRENT", fault_code_name(FAULT_OVERCURRENT));
    TEST_ASSERT_EQUAL_STRING("INTERNAL", fault_code_name(FAULT_INTERNAL));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", fault_code_name((fault_code_t)9));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_has_no_faults);
    RUN_TEST(test_rising_cause_latches_and_logs_once);
    RUN_TEST(test_latch_persists_after_cause_goes_away);
    RUN_TEST(test_TC11_clear_rejected_while_any_cause_present);
    RUN_TEST(test_clear_blocked_by_a_different_still_present_cause);
    RUN_TEST(test_active_code_is_lowest_latched);
    RUN_TEST(test_latch_without_cause_is_clearable);
    RUN_TEST(test_log_does_not_latch);
    RUN_TEST(test_invalid_codes_ignored);
    RUN_TEST(test_TC19_history_overflow_keeps_newest_in_order);
    RUN_TEST(test_history_total_counter_wrap_is_safe);
    RUN_TEST(test_TC22_repeated_fault_cycles_keep_consistent_state);
    RUN_TEST(test_null_manager_fails_safe);
    RUN_TEST(test_fault_names);
    return UNITY_END();
}
