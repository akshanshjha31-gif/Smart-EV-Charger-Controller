/**
 * @file    test_session_manager.c
 * @brief   Unit tests: session counters, end reasons and elapsed time (FR-07; TC-18, TC-20).
 */
#include "unity.h"
#include "session_manager.h"

static session_t s;

void setUp(void)    { session_init(&s); }
void tearDown(void) {}

void test_init_state(void)
{
    TEST_ASSERT_FALSE(session_active(&s));
    TEST_ASSERT_EQUAL_UINT32(0, s.completed_count);
    TEST_ASSERT_EQUAL_UINT32(0, s.total_count);
    TEST_ASSERT_EQUAL(SESSION_END_NONE, s.last_reason);
    TEST_ASSERT_EQUAL_UINT32(0, session_elapsed_ms(&s, 12345u));
}

void test_TC18_start_stop_counts_and_elapsed(void)
{
    TEST_ASSERT_TRUE(session_start(&s, 1000u));
    TEST_ASSERT_EQUAL_UINT32(2500u, session_elapsed_ms(&s, 3500u));
    TEST_ASSERT_TRUE(session_stop(&s, 4000u, SESSION_END_USER_STOP));
    TEST_ASSERT_FALSE(session_active(&s));
    TEST_ASSERT_EQUAL_UINT32(3000u, session_elapsed_ms(&s, 999999u)); /* frozen after stop */
    TEST_ASSERT_EQUAL_UINT32(1, s.completed_count);
    TEST_ASSERT_EQUAL_UINT32(1, s.total_count);
    TEST_ASSERT_EQUAL(SESSION_END_USER_STOP, s.last_reason);
}

void test_only_user_stop_counts_as_completed(void)
{
    session_start(&s, 0u); session_stop(&s, 10u, SESSION_END_FAULT);
    session_start(&s, 20u); session_stop(&s, 30u, SESSION_END_DISCONNECTED);
    session_start(&s, 40u); session_stop(&s, 50u, SESSION_END_USER_STOP);
    TEST_ASSERT_EQUAL_UINT32(1, s.completed_count);
    TEST_ASSERT_EQUAL_UINT32(3, s.total_count);
}

void test_invalid_session_transitions_rejected(void)
{
    TEST_ASSERT_FALSE(session_stop(&s, 5u, SESSION_END_USER_STOP)); /* not active */
    TEST_ASSERT_TRUE(session_start(&s, 10u));
    TEST_ASSERT_FALSE(session_start(&s, 20u));                       /* already active */
    TEST_ASSERT_EQUAL_UINT32(10u, s.start_ms);                       /* unchanged */
    TEST_ASSERT_FALSE(session_stop(&s, 30u, SESSION_END_NONE));      /* bad reason */
    TEST_ASSERT_FALSE(session_stop(&s, 30u, (session_end_reason_t)77));
    TEST_ASSERT_TRUE(session_active(&s));
    TEST_ASSERT_EQUAL_UINT32(0, s.total_count);
}

void test_TC20_elapsed_across_tick_rollover(void)
{
    TEST_ASSERT_TRUE(session_start(&s, 0xFFFFF000u));
    TEST_ASSERT_EQUAL_UINT32(0x1000u + 0x500u, session_elapsed_ms(&s, 0x00000500u));
    TEST_ASSERT_TRUE(session_stop(&s, 0x00002000u, SESSION_END_USER_STOP));
    TEST_ASSERT_EQUAL_UINT32(0x3000u, session_elapsed_ms(&s, 0u));
}

void test_null_safe(void)
{
    session_init(NULL);
    TEST_ASSERT_FALSE(session_start(NULL, 0u));
    TEST_ASSERT_FALSE(session_stop(NULL, 0u, SESSION_END_USER_STOP));
    TEST_ASSERT_FALSE(session_active(NULL));
    TEST_ASSERT_EQUAL_UINT32(0, session_elapsed_ms(NULL, 0u));
}

void test_reason_names(void)
{
    TEST_ASSERT_EQUAL_STRING("USER_STOP", session_end_reason_name(SESSION_END_USER_STOP));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", session_end_reason_name((session_end_reason_t)9));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_state);
    RUN_TEST(test_TC18_start_stop_counts_and_elapsed);
    RUN_TEST(test_only_user_stop_counts_as_completed);
    RUN_TEST(test_invalid_session_transitions_rejected);
    RUN_TEST(test_TC20_elapsed_across_tick_rollover);
    RUN_TEST(test_null_safe);
    RUN_TEST(test_reason_names);
    return UNITY_END();
}
