/*
 * command_parser.h - UART line assembly and command parsing.
 *
 * line_asm_*  collects received bytes into lines of at most CMD_MAX_LEN characters.
 *             If a line gets longer, the rest of it is thrown away up to the next
 *             CR/LF, and LINE_OVERFLOW is reported once for that line.
 * cmd_parse() checks the syntax of one line and fills in a command_t. Checks that
 *             depend on the configuration (e.g. the current range) are left to the
 *             caller.
 */
#ifndef COMMAND_PARSER_H
#define COMMAND_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_config.h"
#include "app_types.h"

typedef enum {
    LINE_NONE = 0,      /* byte consumed, no line yet (empty lines also give this) */
    LINE_READY,         /* complete line available from line_asm_line() */
    LINE_OVERFLOW       /* the line just ended was too long and was dropped */
} line_status_t;

typedef struct {
    char     buf[CMD_MAX_LEN + 1u];
    uint32_t len;
    bool     overflow;
} line_asm_t;

void line_asm_init(line_asm_t *la);

/* Feed one byte. Backspace and DEL remove the last character (for terminal use). */
line_status_t line_asm_push(line_asm_t *la, char c);

/* Valid after LINE_READY until the next line_asm_push(). */
static inline const char *line_asm_line(const line_asm_t *la) { return la->buf; }

typedef enum {
    CMD_HELP = 0,
    CMD_STATUS,
    CMD_CONNECT,
    CMD_DISCONNECT,
    CMD_READY,
    CMD_START,
    CMD_STOP,
    CMD_SET_CURRENT,
    CMD_INJECT,
    CMD_FAULTS,
    CMD_CLEAR_FAULT,
    CMD_CONFIG_SAVE,
    CMD_CONFIG_LOAD,
    CMD_HEARTBEAT,
    CMD_COUNT
} cmd_id_t;

typedef enum {
    PARSE_OK = 0,
    PARSE_EMPTY,        /* whitespace only */
    PARSE_BAD_CHAR,     /* control or non-ASCII character */
    PARSE_UNKNOWN,
    PARSE_MISSING_ARG,
    PARSE_EXTRA_ARG,
    PARSE_BAD_NUMBER,
    PARSE_BAD_ARG,
    PARSE_TOO_LONG
} parse_result_t;

/* 5 digits is plenty for any value we accept and can never overflow a uint32_t. */
#define CMD_MAX_NUMBER_DIGITS 5u

typedef struct {
    cmd_id_t      id;
    uint32_t      value;    /* SET_CURRENT: amps, not range-checked yet */
    inject_kind_t inject;   /* INJECT: what to simulate */
} command_t;

/* Case-insensitive; tokens are separated by spaces or tabs. */
parse_result_t cmd_parse(const char *line, command_t *out);

const char *cmd_parse_result_name(parse_result_t result);
const char *cmd_inject_name(inject_kind_t kind);

#endif /* COMMAND_PARSER_H */
