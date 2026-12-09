/**
 * @file    test_command_parser.c
 * @brief   Unit tests: line assembly, overflow policy and parsing (FR-03; TC-12, TC-13, TC-14).
 */
#include "unity.h"
#include "command_parser.h"

#include <string.h>

static line_asm_t la;

void setUp(void)    { line_asm_init(&la); }
void tearDown(void) {}

/* Feed a string; return the status of the last byte and count READY/OVERFLOW events. */
static line_status_t feed(const char *s, int *ready, int *overflow)
{
    line_status_t st = LINE_NONE;
    for (; *s != '\0'; s++) {
        st = line_asm_push(&la, *s);
        if (st == LINE_READY && ready) { (*ready)++; }
        if (st == LINE_OVERFLOW && overflow) { (*overflow)++; }
    }
    return st;
}

/* ---------------------------------------------------------------- line assembly */

void test_line_terminators_cr_lf_crlf(void)
{
    TEST_ASSERT_EQUAL(LINE_READY, feed("STATUS\r", NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("STATUS", line_asm_line(&la));
    TEST_ASSERT_EQUAL(LINE_READY, feed("HELP\n", NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("HELP", line_asm_line(&la));
    int ready = 0;
    feed("START\r\n", &ready, NULL);           /* LF of CRLF is an empty line: ignored */
    TEST_ASSERT_EQUAL_INT(1, ready);
}

void test_empty_lines_ignored(void)
{
    int ready = 0;
    feed("\r\n\r\n\n\r", &ready, NULL);
    TEST_ASSERT_EQUAL_INT(0, ready);
}

void test_backspace_edits_line(void)
{
    TEST_ASSERT_EQUAL(LINE_READY, feed("STAX\bTUS\r", NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("STATUS", line_asm_line(&la));
    TEST_ASSERT_EQUAL(LINE_NONE, feed("\b\b\x7f", NULL, NULL)); /* backspace on empty: safe */
}

void test_TC13_max_length_line_accepted(void)
{
    char line[CMD_MAX_LEN + 2u];
    memset(line, 'A', CMD_MAX_LEN);
    line[CMD_MAX_LEN] = '\r';
    line[CMD_MAX_LEN + 1u] = '\0';
    TEST_ASSERT_EQUAL(LINE_READY, feed(line, NULL, NULL));
    TEST_ASSERT_EQUAL_UINT32(CMD_MAX_LEN, (uint32_t)strlen(line_asm_line(&la)));
}

void test_TC13_overlong_line_discarded_once_and_buffer_intact(void)
{
    int ready = 0, overflow = 0;
    char big[1000];
    memset(big, 'X', sizeof big - 1u);
    big[sizeof big - 1u] = '\0';
    feed(big, &ready, &overflow);
    TEST_ASSERT_EQUAL_INT(0, ready);
    TEST_ASSERT_EQUAL_UINT32(CMD_MAX_LEN, la.len);     /* never grew past the limit */
    TEST_ASSERT_EQUAL(LINE_OVERFLOW, feed("\r", NULL, NULL));
    TEST_ASSERT_EQUAL(LINE_NONE, feed("\n", NULL, NULL)); /* reported only once */
    /* The next normal line works. */
    TEST_ASSERT_EQUAL(LINE_READY, feed("STATUS\r", NULL, NULL));
    TEST_ASSERT_EQUAL_STRING("STATUS", line_asm_line(&la));
}

void test_TC13_one_char_over_limit_overflows(void)
{
    char line[CMD_MAX_LEN + 3u];
    memset(line, 'A', CMD_MAX_LEN + 1u);
    line[CMD_MAX_LEN + 1u] = '\r';
    line[CMD_MAX_LEN + 2u] = '\0';
    TEST_ASSERT_EQUAL(LINE_OVERFLOW, feed(line, NULL, NULL));
}

/* ---------------------------------------------------------------- parsing */

static command_t c;

void test_all_simple_commands_parse(void)
{
    const struct { const char *s; cmd_id_t id; } t[] = {
        { "HELP", CMD_HELP }, { "STATUS", CMD_STATUS }, { "CONNECT", CMD_CONNECT },
        { "DISCONNECT", CMD_DISCONNECT }, { "READY", CMD_READY }, { "START", CMD_START },
        { "STOP", CMD_STOP }, { "FAULTS", CMD_FAULTS }, { "CLEAR_FAULT", CMD_CLEAR_FAULT },
        { "CONFIG_SAVE", CMD_CONFIG_SAVE }, { "CONFIG_LOAD", CMD_CONFIG_LOAD },
        { "HEARTBEAT", CMD_HEARTBEAT },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        TEST_ASSERT_EQUAL_MESSAGE(PARSE_OK, cmd_parse(t[i].s, &c), t[i].s);
        TEST_ASSERT_EQUAL_MESSAGE(t[i].id, c.id, t[i].s);
    }
}

void test_case_insensitive_and_whitespace_tolerant(void)
{
    TEST_ASSERT_EQUAL(PARSE_OK, cmd_parse("  sTaTuS  ", &c));
    TEST_ASSERT_EQUAL(CMD_STATUS, c.id);
    TEST_ASSERT_EQUAL(PARSE_OK, cmd_parse("\tset_current\t \t20 ", &c));
    TEST_ASSERT_EQUAL(CMD_SET_CURRENT, c.id);
    TEST_ASSERT_EQUAL_UINT32(20, c.value);
}

void test_set_current_values(void)
{
    TEST_ASSERT_EQUAL(PARSE_OK, cmd_parse("SET_CURRENT 6", &c));
    TEST_ASSERT_EQUAL_UINT32(6, c.value);
    TEST_ASSERT_EQUAL(PARSE_OK, cmd_parse("SET_CURRENT 00032", &c));
    TEST_ASSERT_EQUAL_UINT32(32, c.value);
    TEST_ASSERT_EQUAL(PARSE_OK, cmd_parse("SET_CURRENT 99999", &c)); /* range checked by app */
    TEST_ASSERT_EQUAL_UINT32(99999, c.value);
}

void test_TC14_invalid_numbers_rejected(void)
{
    const char *bad[] = {
        "SET_CURRENT -5", "SET_CURRENT +5", "SET_CURRENT 1.5", "SET_CURRENT 0x10",
        "SET_CURRENT 16A", "SET_CURRENT A16", "SET_CURRENT 100000", "SET_CURRENT 4294967312",
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        TEST_ASSERT_EQUAL_MESSAGE(PARSE_BAD_NUMBER, cmd_parse(bad[i], &c), bad[i]);
    }
}

void test_inject_arguments(void)
{
    const struct { const char *s; inject_kind_t k; } t[] = {
        { "INJECT OVERCURRENT", INJECT_OVERCURRENT }, { "INJECT overtemp", INJECT_OVERTEMP },
        { "INJECT OVERVOLTAGE", INJECT_OVERVOLTAGE },
        { "INJECT EMERGENCY_STOP", INJECT_EMERGENCY_STOP }, { "INJECT CLEAR", INJECT_CLEAR },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        TEST_ASSERT_EQUAL_MESSAGE(PARSE_OK, cmd_parse(t[i].s, &c), t[i].s);
        TEST_ASSERT_EQUAL(CMD_INJECT, c.id);
        TEST_ASSERT_EQUAL_MESSAGE(t[i].k, c.inject, t[i].s);
    }
    TEST_ASSERT_EQUAL(PARSE_BAD_ARG, cmd_parse("INJECT FIRE", &c));
    TEST_ASSERT_EQUAL(PARSE_MISSING_ARG, cmd_parse("INJECT", &c));
}

void test_TC12_malformed_commands_rejected(void)
{
    TEST_ASSERT_EQUAL(PARSE_UNKNOWN, cmd_parse("CHARGE", &c));
    TEST_ASSERT_EQUAL(PARSE_UNKNOWN, cmd_parse("STAT", &c));
    TEST_ASSERT_EQUAL(PARSE_UNKNOWN, cmd_parse("STATUSX", &c));
    TEST_ASSERT_EQUAL(PARSE_UNKNOWN, cmd_parse("SET CURRENT 10", &c));
    TEST_ASSERT_EQUAL(PARSE_MISSING_ARG, cmd_parse("SET_CURRENT", &c));
    TEST_ASSERT_EQUAL(PARSE_EXTRA_ARG, cmd_parse("START NOW", &c));
    TEST_ASSERT_EQUAL(PARSE_EXTRA_ARG, cmd_parse("SET_CURRENT 10 20", &c));
    TEST_ASSERT_EQUAL(PARSE_EXTRA_ARG, cmd_parse("INJECT OVERTEMP OVERCURRENT", &c));
    TEST_ASSERT_EQUAL(PARSE_BAD_CHAR, cmd_parse("STA\x01TUS", &c));
    TEST_ASSERT_EQUAL(PARSE_BAD_CHAR, cmd_parse("STATUS\x7f", &c));
    TEST_ASSERT_EQUAL(PARSE_BAD_CHAR, cmd_parse("ST\xC3\xA4TUS", &c));
    TEST_ASSERT_EQUAL(PARSE_EMPTY, cmd_parse("", &c));
    TEST_ASSERT_EQUAL(PARSE_EMPTY, cmd_parse("   \t ", &c));
    TEST_ASSERT_EQUAL(PARSE_EMPTY, cmd_parse(NULL, &c));
}

void test_parse_does_not_modify_output_on_error(void)
{
    c.id = CMD_HELP; c.value = 7u;
    TEST_ASSERT_EQUAL(PARSE_BAD_NUMBER, cmd_parse("SET_CURRENT x", &c));
    TEST_ASSERT_EQUAL(CMD_HELP, c.id);
    TEST_ASSERT_EQUAL_UINT32(7u, c.value);
}

void test_TC13_direct_parse_of_overlong_line_is_bounded(void)
{
    char big[200];
    memset(big, 'S', sizeof big - 1u);
    big[sizeof big - 1u] = '\0';
    TEST_ASSERT_EQUAL(PARSE_TOO_LONG, cmd_parse(big, &c));
}

void test_result_names(void)
{
    TEST_ASSERT_EQUAL_STRING("unknown_command", cmd_parse_result_name(PARSE_UNKNOWN));
    TEST_ASSERT_EQUAL_STRING("line_too_long", cmd_parse_result_name(PARSE_TOO_LONG));
    TEST_ASSERT_EQUAL_STRING("EMERGENCY_STOP", cmd_inject_name(INJECT_EMERGENCY_STOP));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", cmd_inject_name(INJECT_COUNT));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_line_terminators_cr_lf_crlf);
    RUN_TEST(test_empty_lines_ignored);
    RUN_TEST(test_backspace_edits_line);
    RUN_TEST(test_TC13_max_length_line_accepted);
    RUN_TEST(test_TC13_overlong_line_discarded_once_and_buffer_intact);
    RUN_TEST(test_TC13_one_char_over_limit_overflows);
    RUN_TEST(test_all_simple_commands_parse);
    RUN_TEST(test_case_insensitive_and_whitespace_tolerant);
    RUN_TEST(test_set_current_values);
    RUN_TEST(test_TC14_invalid_numbers_rejected);
    RUN_TEST(test_inject_arguments);
    RUN_TEST(test_TC12_malformed_commands_rejected);
    RUN_TEST(test_parse_does_not_modify_output_on_error);
    RUN_TEST(test_TC13_direct_parse_of_overlong_line_is_bounded);
    RUN_TEST(test_result_names);
    return UNITY_END();
}
