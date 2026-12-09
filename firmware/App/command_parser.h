/**
 * @file    command_parser.h
 * @brief   Bounded line assembly and text-command parsing (FR-03). Portable C99.
 *
 * Two independent parts:
 *   1. line_asm_*  : turns a byte stream into complete lines, enforcing CMD_MAX_LEN.
 *                    Overflow policy (FR-03.4): once a line exceeds the limit, all further
 *                    bytes up to the next CR/LF are discarded and LINE_OVERFLOW is reported
 *                    exactly once for that line.
 *   2. cmd_parse() : converts one line into a command_t. It checks syntax only;
 *                    value ranges that depend on the configuration are checked by the caller.
 */
#ifndef COMMAND_PARSER_H
#define COMMAND_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_config.h"
#include "app_types.h"

/* ---------------------------------------------------------------- line assembly */

typedef enum {
    LINE_NONE = 0,  /**< byte consumed, no complete line yet (also: empty line ignored) */
    LINE_READY,     /**< a complete line is available via line_asm_line()              */
    LINE_OVERFLOW   /**< the line just terminated was too long and has been discarded  */
} line_status_t;

typedef struct {
    char     buf[CMD_MAX_LEN + 1u]; /* +1 for the NUL terminator */
    uint32_t len;
    bool     overflow;
} line_asm_t;

void          line_asm_init(line_asm_t *la);
/** Feed one received byte. Backspace (0x08) and DEL (0x7F) remove the last character. */
line_status_t line_asm_push(line_asm_t *la, char c);
/** The completed line; valid after LINE_READY until the next line_asm_push(). */
const char   *line_asm_line(const line_asm_t *la);

/* ---------------------------------------------------------------- command parsing */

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
    PARSE_EMPTY,        /**< blank line (only whitespace)              */
    PARSE_BAD_CHAR,     /**< non-printable character in the line       */
    PARSE_UNKNOWN,      /**< unknown command keyword                   */
    PARSE_MISSING_ARG,  /**< command needs an argument                 */
    PARSE_EXTRA_ARG,    /**< command got more arguments than it takes  */
    PARSE_BAD_NUMBER,   /**< argument is not a plain decimal number    */
    PARSE_BAD_ARG,      /**< argument keyword not recognised           */
    PARSE_TOO_LONG      /**< line longer than CMD_MAX_LEN              */
} parse_result_t;

/** Largest number of decimal digits accepted for a numeric argument (avoids overflow). */
#define CMD_MAX_NUMBER_DIGITS 5u

typedef struct {
    cmd_id_t      id;
    uint32_t      value;   /**< CMD_SET_CURRENT: amps (range not yet checked) */
    inject_kind_t inject;  /**< CMD_INJECT: what to inject                     */
} command_t;

/** Parse one NUL-terminated line (case-insensitive, space/tab separated). */
parse_result_t cmd_parse(const char *line, command_t *out);

const char *cmd_parse_result_name(parse_result_t r);
const char *cmd_inject_name(inject_kind_t k);

#endif /* COMMAND_PARSER_H */
