/**
 * @file    test_charger_sm.c
 * @brief   Host unit tests for the charging state machine (FR-01).
 *
 * TC numbers match the test scenarios in docs/test_plan.md (master prompt section 8).
 * The expected transition table below is written independently from the table in
 * charger_sm.c, taken directly from docs/state_machine.md section 3.
 */
#include "unity.h"
#include "charger_sm.h"

#include <stdint.h>
#include <stdio.h>

static charger_sm_t sm;
static const charger_permissives_t ALL_OK  = { true, true, true, true };
static const charger_permissives_t NONE_OK = { false, false, false, false };

void setUp(void)    { charger_sm_init(&sm); }
void tearDown(void) {}

/* Drive the machine from IDLE into the requested state using legal events only. */
static void goto_state(charger_state_t target)
{
    charger_sm_init(&sm);
    switch (target) {
    case CHARGER_IDLE: break;
    case CHARGER_CONNECTED:
        TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_CONNECT, &ALL_OK)); break;
    case CHARGER_READY:
        goto_state(CHARGER_CONNECTED);
        TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_READY, &ALL_OK)); break;
    case CHARGER_CHARGING:
        goto_state(CHARGER_READY);
        TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_START, &ALL_OK)); break;
    case CHARGER_COMPLETED:
        goto_state(CHARGER_CHARGING);
        TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_STOP, &ALL_OK)); break;
    case CHARGER_FAULT:
        TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_FAULT, &ALL_OK)); break;
    default:
        TEST_FAIL_MESSAGE("bad target");
    }
    TEST_ASSERT_EQUAL(target, charger_sm_state(&sm));
}

/* ---------------------------------------------------------------- TC-01 / TC-02 */
void test_TC01_startup_is_idle(void)
{
    TEST_ASSERT_EQUAL(CHARGER_IDLE, charger_sm_state(&sm));
}

void test_TC02_startup_contactor_request_off(void)
{
    /* Covers the state-machine request only; the GPIO level is verified on target. */
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
}

/* ---------------------------------------------------------------- TC-03 */
void test_TC03_start_from_idle_rejected(void)
{
    TEST_ASSERT_EQUAL(SM_REJ_NOT_READY, charger_sm_handle(&sm, EV_START, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_IDLE, charger_sm_state(&sm));
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
}

/* ---------------------------------------------------------------- TC-04 / TC-05 / TC-06 */
void test_TC04_connect_and_ready_succeed(void)
{
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_CONNECT, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_CONNECTED, charger_sm_state(&sm));
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_READY, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_READY, charger_sm_state(&sm));
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
}

void test_TC05_start_from_ready_with_permissives(void)
{
    goto_state(CHARGER_READY);
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_START, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_CHARGING, charger_sm_state(&sm));
    TEST_ASSERT_TRUE(charger_sm_contactor_request(&sm));
}

void test_TC06_stop_ends_charging(void)
{
    goto_state(CHARGER_CHARGING);
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_STOP, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_COMPLETED, charger_sm_state(&sm));
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
}

/* ---------------------------------------------------------------- guards (FR-01.4 / 01.5) */
void test_ready_rejected_when_each_readiness_permissive_fails(void)
{
    const charger_permissives_t cases[] = {
        { false, true,  true,  true },
        { true,  false, true,  true },
        { true,  true,  false, true },
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        goto_state(CHARGER_CONNECTED);
        TEST_ASSERT_EQUAL(SM_REJ_PERMISSIVE_FAILED, charger_sm_handle(&sm, EV_READY, &cases[i]));
        TEST_ASSERT_EQUAL(CHARGER_CONNECTED, charger_sm_state(&sm));
    }
    /* current_limit_valid is not a readiness condition */
    goto_state(CHARGER_CONNECTED);
    const charger_permissives_t no_limit = { true, true, true, false };
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_READY, &no_limit));
}

void test_start_rejected_when_each_start_permissive_fails(void)
{
    const charger_permissives_t cases[] = {
        { false, true,  true,  true  },
        { true,  false, true,  true  },
        { true,  true,  false, true  },
        { true,  true,  true,  false },
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        goto_state(CHARGER_READY);
        TEST_ASSERT_EQUAL(SM_REJ_PERMISSIVE_FAILED, charger_sm_handle(&sm, EV_START, &cases[i]));
        TEST_ASSERT_EQUAL(CHARGER_READY, charger_sm_state(&sm));
        TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
    }
}

void test_null_permissives_fail_safe(void)
{
    goto_state(CHARGER_READY);
    TEST_ASSERT_EQUAL(SM_REJ_PERMISSIVE_FAILED, charger_sm_handle(&sm, EV_START, NULL));
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
    /* Unguarded transitions (e.g. FAULT) still work without permissives. */
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_FAULT, NULL));
    TEST_ASSERT_EQUAL(CHARGER_FAULT, charger_sm_state(&sm));
}

/* ---------------------------------------------------------------- full table (FR-01.2) */
typedef struct { charger_state_t next; sm_result_t res; } expect_t;
#define A(s)  { (s), SM_OK }
#define R(r)  { CHARGER_STATE_COUNT, (r) } /* next = "unchanged" */

/* Rows: state; columns: CONNECT, DISCONNECT, READY, START, STOP, CLEAR_FAULT, FAULT */
static const expect_t EXPECTED[CHARGER_STATE_COUNT][CHARGER_EVENT_COUNT] = {
    /* IDLE */      { A(CHARGER_CONNECTED), R(SM_REJ_NOT_CONNECTED), R(SM_REJ_NOT_CONNECTED), R(SM_REJ_NOT_READY),       R(SM_REJ_NOT_CHARGING), R(SM_REJ_NO_FAULT),     A(CHARGER_FAULT) },
    /* CONNECTED */ { R(SM_REJ_ALREADY_CONNECTED), A(CHARGER_IDLE),      A(CHARGER_READY),        R(SM_REJ_NOT_READY),       R(SM_REJ_NOT_CHARGING), R(SM_REJ_NO_FAULT),     A(CHARGER_FAULT) },
    /* READY */     { R(SM_REJ_ALREADY_CONNECTED), A(CHARGER_IDLE),      R(SM_REJ_ALREADY_READY), A(CHARGER_CHARGING),       R(SM_REJ_NOT_CHARGING), R(SM_REJ_NO_FAULT),     A(CHARGER_FAULT) },
    /* CHARGING */  { R(SM_REJ_ALREADY_CONNECTED), A(CHARGER_IDLE),      R(SM_REJ_ALREADY_READY), R(SM_REJ_ALREADY_CHARGING), A(CHARGER_COMPLETED),  R(SM_REJ_NO_FAULT),     A(CHARGER_FAULT) },
    /* COMPLETED */ { R(SM_REJ_ALREADY_CONNECTED), A(CHARGER_IDLE),      A(CHARGER_READY),        R(SM_REJ_NOT_READY),       R(SM_REJ_NOT_CHARGING), R(SM_REJ_NO_FAULT),     A(CHARGER_FAULT) },
    /* FAULT */     { R(SM_REJ_FAULT_ACTIVE),      R(SM_REJ_FAULT_ACTIVE),   R(SM_REJ_FAULT_ACTIVE),  R(SM_REJ_FAULT_ACTIVE),    R(SM_REJ_FAULT_ACTIVE), A(CHARGER_IDLE),        A(CHARGER_FAULT) },
};
#undef A
#undef R

void test_every_state_event_pair_matches_design_table(void)
{
    char msg[96];
    for (int s = 0; s < CHARGER_STATE_COUNT; s++) {
        for (int e = 0; e < CHARGER_EVENT_COUNT; e++) {
            goto_state((charger_state_t)s);
            const expect_t *x = &EXPECTED[s][e];
            sm_result_t r = charger_sm_handle(&sm, (charger_event_t)e, &ALL_OK);
            snprintf(msg, sizeof msg, "state=%s event=%s",
                     charger_sm_state_name((charger_state_t)s),
                     charger_sm_event_name((charger_event_t)e));
            TEST_ASSERT_EQUAL_MESSAGE(x->res, r, msg);
            charger_state_t want = (x->next == CHARGER_STATE_COUNT) ? (charger_state_t)s : x->next;
            TEST_ASSERT_EQUAL_MESSAGE(want, charger_sm_state(&sm), msg);
            TEST_ASSERT_EQUAL_MESSAGE(want == CHARGER_CHARGING,
                                      charger_sm_contactor_request(&sm), msg);
        }
    }
}

/* ---------------------------------------------------------------- TC-07..TC-10 (SM part) */
void test_TC07_10_fault_from_every_state_forces_contactor_off(void)
{
    /* The four injected fault types all reach the SM as EV_FAULT; the per-sensor
     * detection is tested in the safety-monitor tests. */
    for (int s = 0; s < CHARGER_STATE_COUNT; s++) {
        goto_state((charger_state_t)s);
        TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_FAULT, &NONE_OK));
        TEST_ASSERT_EQUAL(CHARGER_FAULT, charger_sm_state(&sm));
        TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
    }
}

/* ---------------------------------------------------------------- TC-11 */
void test_TC11_clear_fault_rejected_while_cause_active(void)
{
    goto_state(CHARGER_FAULT);
    const charger_permissives_t cause_active = { false, true, true, true };
    TEST_ASSERT_EQUAL(SM_REJ_FAULT_CAUSE_ACTIVE,
                      charger_sm_handle(&sm, EV_CLEAR_FAULT, &cause_active));
    TEST_ASSERT_EQUAL(CHARGER_FAULT, charger_sm_state(&sm));

    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_CLEAR_FAULT, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_IDLE, charger_sm_state(&sm)); /* full sequence required again */
}

void test_normal_commands_cannot_leave_fault(void)
{
    const charger_event_t cmds[] = { EV_CONNECT, EV_DISCONNECT, EV_READY, EV_START, EV_STOP };
    goto_state(CHARGER_FAULT);
    for (unsigned i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        TEST_ASSERT_EQUAL(SM_REJ_FAULT_ACTIVE, charger_sm_handle(&sm, cmds[i], &ALL_OK));
        TEST_ASSERT_EQUAL(CHARGER_FAULT, charger_sm_state(&sm));
        TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
    }
}

void test_fault_processed_before_same_cycle_start_keeps_contactor_off(void)
{
    /* Control-cycle order (state_machine.md section 5): EV_FAULT first, then queued commands. */
    goto_state(CHARGER_READY);
    TEST_ASSERT_EQUAL(SM_OK, charger_sm_handle(&sm, EV_FAULT, &NONE_OK));
    TEST_ASSERT_EQUAL(SM_REJ_FAULT_ACTIVE, charger_sm_handle(&sm, EV_START, &ALL_OK));
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
}

/* ---------------------------------------------------------------- robustness */
void test_invalid_event_rejected(void)
{
    goto_state(CHARGER_CHARGING);
    TEST_ASSERT_EQUAL(SM_REJ_INVALID_EVENT,
                      charger_sm_handle(&sm, (charger_event_t)CHARGER_EVENT_COUNT, &ALL_OK));
    TEST_ASSERT_EQUAL(SM_REJ_INVALID_EVENT, charger_sm_handle(&sm, (charger_event_t)-1, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_CHARGING, charger_sm_state(&sm));
}

void test_corrupted_state_fails_safe(void)
{
    sm.state = (charger_state_t)42;
    TEST_ASSERT_FALSE(charger_sm_contactor_request(&sm));
    TEST_ASSERT_EQUAL(CHARGER_FAULT, charger_sm_state(&sm));
    TEST_ASSERT_EQUAL(SM_REJ_INVALID_STATE, charger_sm_handle(&sm, EV_START, &ALL_OK));
    TEST_ASSERT_EQUAL(CHARGER_FAULT, sm.state);
}

void test_null_instance_is_safe(void)
{
    charger_sm_init(NULL);
    TEST_ASSERT_EQUAL(SM_REJ_INVALID_STATE, charger_sm_handle(NULL, EV_CONNECT, &ALL_OK));
    TEST_ASSERT_FALSE(charger_sm_contactor_request(NULL));
    TEST_ASSERT_EQUAL(CHARGER_FAULT, charger_sm_state(NULL));
}

void test_names_cover_all_values(void)
{
    TEST_ASSERT_EQUAL_STRING("CHARGING", charger_sm_state_name(CHARGER_CHARGING));
    TEST_ASSERT_EQUAL_STRING("INVALID", charger_sm_state_name(CHARGER_STATE_COUNT));
    TEST_ASSERT_EQUAL_STRING("CLEAR_FAULT", charger_sm_event_name(EV_CLEAR_FAULT));
    TEST_ASSERT_EQUAL_STRING("fault_cause_active", charger_sm_result_name(SM_REJ_FAULT_CAUSE_ACTIVE));
    TEST_ASSERT_EQUAL_STRING("unknown", charger_sm_result_name(SM_RESULT_COUNT));
}

/* ---------------------------------------------------------------- TC-21 / TC-22 */
static uint32_t lcg_state = 12345u;
static uint32_t lcg_next(void)
{
    lcg_state = lcg_state * 1664525u + 1013904223u; /* deterministic, reproducible */
    return lcg_state >> 8;
}

void test_TC21_TC22_random_event_sequences_preserve_invariants(void)
{
    char msg[96];
    charger_sm_init(&sm);
    for (uint32_t i = 0; i < 100000u; i++) {
        charger_event_t ev = (charger_event_t)(lcg_next() % CHARGER_EVENT_COUNT);
        charger_permissives_t p = {
            (lcg_next() & 3u) != 0u, (lcg_next() & 7u) != 0u,
            (lcg_next() & 7u) != 0u, (lcg_next() & 7u) != 0u
        };
        charger_state_t before = charger_sm_state(&sm);
        sm_result_t r = charger_sm_handle(&sm, ev, &p);
        charger_state_t after = charger_sm_state(&sm);
        snprintf(msg, sizeof msg, "step=%lu %s+%s->%s", (unsigned long)i,
                 charger_sm_state_name(before), charger_sm_event_name(ev),
                 charger_sm_state_name(after));

        /* I1: state always valid */
        TEST_ASSERT_TRUE_MESSAGE(after < CHARGER_STATE_COUNT, msg);
        /* I2: rejected events never change state */
        if (r != SM_OK) { TEST_ASSERT_EQUAL_MESSAGE(before, after, msg); }
        /* I3: accepted result must be the designed one */
        const expect_t *x = &EXPECTED[before][ev];
        if (r == SM_OK) { TEST_ASSERT_EQUAL_MESSAGE(x->next, after, msg); }
        /* I4: contactor ON <=> CHARGING */
        TEST_ASSERT_EQUAL_MESSAGE(after == CHARGER_CHARGING, charger_sm_contactor_request(&sm), msg);
        /* I5: CHARGING only entered from READY with all start permissives */
        if (after == CHARGER_CHARGING && before != CHARGER_CHARGING) {
            TEST_ASSERT_EQUAL_MESSAGE(CHARGER_READY, before, msg);
            TEST_ASSERT_TRUE_MESSAGE(p.no_fault_cause_active && p.config_valid &&
                                     p.sensors_valid && p.current_limit_valid, msg);
        }
        /* I6: a FAULT event always ends in FAULT */
        if (ev == EV_FAULT) { TEST_ASSERT_EQUAL_MESSAGE(CHARGER_FAULT, after, msg); }
        /* I7: FAULT can only be left via CLEAR_FAULT, to IDLE */
        if (before == CHARGER_FAULT && after != CHARGER_FAULT) {
            TEST_ASSERT_EQUAL_MESSAGE(EV_CLEAR_FAULT, ev, msg);
            TEST_ASSERT_EQUAL_MESSAGE(CHARGER_IDLE, after, msg);
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_TC01_startup_is_idle);
    RUN_TEST(test_TC02_startup_contactor_request_off);
    RUN_TEST(test_TC03_start_from_idle_rejected);
    RUN_TEST(test_TC04_connect_and_ready_succeed);
    RUN_TEST(test_TC05_start_from_ready_with_permissives);
    RUN_TEST(test_TC06_stop_ends_charging);
    RUN_TEST(test_ready_rejected_when_each_readiness_permissive_fails);
    RUN_TEST(test_start_rejected_when_each_start_permissive_fails);
    RUN_TEST(test_null_permissives_fail_safe);
    RUN_TEST(test_every_state_event_pair_matches_design_table);
    RUN_TEST(test_TC07_10_fault_from_every_state_forces_contactor_off);
    RUN_TEST(test_TC11_clear_fault_rejected_while_cause_active);
    RUN_TEST(test_normal_commands_cannot_leave_fault);
    RUN_TEST(test_fault_processed_before_same_cycle_start_keeps_contactor_off);
    RUN_TEST(test_invalid_event_rejected);
    RUN_TEST(test_corrupted_state_fails_safe);
    RUN_TEST(test_null_instance_is_safe);
    RUN_TEST(test_names_cover_all_values);
    RUN_TEST(test_TC21_TC22_random_event_sequences_preserve_invariants);
    return UNITY_END();
}
