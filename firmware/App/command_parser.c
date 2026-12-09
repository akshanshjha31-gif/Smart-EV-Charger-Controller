/**
 * @file    command_parser.c
 * @brief   Bounded line assembly and text-command parsing.
 */
#include "command_parser.h"

#include <stddef.h>
#include <string.h>

/* ================================================================ line assembly */

void line_asm_init(line_asm_t *la)
{
    if (la != NULL) {
        la->len = 0u;
        la->overflow = false;
        la->buf[0] = '\0';
    }
}

line_status_t line_asm_push(line_asm_t *la, char c)
{
    if (la == NULL) {
        return LINE_NONE;
    }

    if ((c == '\r') || (c == '\n')) {
        line_status_t st = LINE_NONE;
        if (la->overflow) {
            st = LINE_OVERFLOW;            /* report the discarded line once        */
        } else if (la->len > 0u) {
            la->buf[la->len] = '\0';
            st = LINE_READY;               /* empty lines (e.g. LF of CRLF) ignored */
        }
        la->len = 0u;                      /* buf stays valid until the next byte   */
        la->overflow = false;
        return st;
    }

    if (la->overflow) {
        return LINE_NONE;                  /* discarding until the next terminator  */
    }

    if ((c == '\b') || (c == (char)0x7F)) {
        if (la->len > 0u) {
            la->len--;
        }
        return LINE_NONE;
    }

    if (la->len >= CMD_MAX_LEN) {
        la->overflow = true;               /* never write beyond buf[CMD_MAX_LEN-1] */
        return LINE_NONE;
    }

    la->buf[la->len] = c;
    la->len++;
    return LINE_NONE;
}

const char *line_asm_line(const line_asm_t *la)
{
    return (la != NULL) ? la->buf : "";
}

/* ================================================================ parsing */

typedef enum { ARG_NONE = 0, ARG_NUMBER, ARG_INJECT } arg_kind_t;

typedef struct {
    const char *name;
    cmd_id_t    id;
    arg_kind_t  arg;
} cmd_entry_t;

static const cmd_entry_t k_commands[] = {
    { "HELP",        CMD_HELP,        ARG_NONE   },
    { "STATUS",      CMD_STATUS,      ARG_NONE   },
    { "CONNECT",     CMD_CONNECT,     ARG_NONE   },
    { "DISCONNECT",  CMD_DISCONNECT,  ARG_NONE   },
    { "READY",       CMD_READY,       ARG_NONE   },
    { "START",       CMD_START,       ARG_NONE   },
    { "STOP",        CMD_STOP,        ARG_NONE   },
    { "SET_CURRENT", CMD_SET_CURRENT, ARG_NUMBER },
    { "INJECT",      CMD_INJECT,      ARG_INJECT },
    { "FAULTS",      CMD_FAULTS,      ARG_NONE   },
    { "CLEAR_FAULT", CMD_CLEAR_FAULT, ARG_NONE   },
    { "CONFIG_SAVE", CMD_CONFIG_SAVE, ARG_NONE   },
    { "CONFIG_LOAD", CMD_CONFIG_LOAD, ARG_NONE   },
    { "HEARTBEAT",   CMD_HEARTBEAT,   ARG_NONE   },
};

static const char *const k_inject_names[INJECT_COUNT] = {
    "OVERCURRENT", "OVERTEMP", "OVERVOLTAGE", "EMERGENCY_STOP", "CLEAR"
};

#define MAX_TOKENS 3u /* command + argument + one more to detect extra arguments */

static bool is_space(char c) { return (c == ' ') || (c == '\t'); }

static char to_upper(char c)
{
    return ((c >= 'a') && (c <= 'z')) ? (char)(c - ('a' - 'A')) : c;
}

static parse_result_t parse_number(const char *s, uint32_t *out)
{
    uint32_t v = 0u;
    uint32_t digits = 0u;

    for (; *s != '\0'; s++) {
        if ((*s < '0') || (*s > '9')) {
            return PARSE_BAD_NUMBER;        /* rejects sign, '.', hex, trailing text */
        }
        if (++digits > CMD_MAX_NUMBER_DIGITS) {
            return PARSE_BAD_NUMBER;        /* bounded: 99999 fits easily in uint32_t */
        }
        v = (v * 10u) + (uint32_t)(*s - '0');
    }
    if (digits == 0u) {
        return PARSE_BAD_NUMBER;
    }
    *out = v;
    return PARSE_OK;
}

parse_result_t cmd_parse(const char *line, command_t *out)
{
    if ((line == NULL) || (out == NULL)) {
        return PARSE_EMPTY;
    }

    /* Copy into a bounded, upper-case work buffer and split it into tokens in place. */
    char work[CMD_MAX_LEN + 1u];
    uint32_t n = 0u;
    for (; line[n] != '\0'; n++) {
        if (n >= CMD_MAX_LEN) {
            return PARSE_TOO_LONG;
        }
        const char c = line[n];
        if (!is_space(c) && ((c < 0x21) || (c > 0x7E))) {
            return PARSE_BAD_CHAR;
        }
        work[n] = to_upper(c);
    }
    work[n] = '\0';

    const char *tok[MAX_TOKENS] = { NULL, NULL, NULL };
    uint32_t ntok = 0u;
    for (uint32_t i = 0u; (i < n) && (ntok < MAX_TOKENS); ) {
        while ((i < n) && is_space(work[i])) { work[i] = '\0'; i++; }
        if (i >= n) { break; }
        tok[ntok++] = &work[i];
        while ((i < n) && !is_space(work[i])) { i++; }
    }
    /* Whitespace after a token is overwritten with NUL by the next loop pass, so tok[0]
     * and tok[1] are always terminated; tok[2] is only used to detect an extra argument. */
    if (ntok == 0u) {
        return PARSE_EMPTY;
    }

    const cmd_entry_t *e = NULL;
    for (uint32_t i = 0u; i < (sizeof k_commands / sizeof k_commands[0]); i++) {
        if (strcmp(tok[0], k_commands[i].name) == 0) {
            e = &k_commands[i];
            break;
        }
    }
    if (e == NULL) {
        return PARSE_UNKNOWN;
    }

    const uint32_t needed = (e->arg == ARG_NONE) ? 1u : 2u;
    if (ntok < needed) {
        return PARSE_MISSING_ARG;
    }
    if (ntok > needed) {
        return PARSE_EXTRA_ARG;
    }

    command_t cmd = { e->id, 0u, INJECT_CLEAR };

    if (e->arg == ARG_NUMBER) {
        const parse_result_t r = parse_number(tok[1], &cmd.value);
        if (r != PARSE_OK) {
            return r;
        }
    } else if (e->arg == ARG_INJECT) {
        uint32_t k = 0u;
        while ((k < (uint32_t)INJECT_COUNT) && (strcmp(tok[1], k_inject_names[k]) != 0)) {
            k++;
        }
        if (k >= (uint32_t)INJECT_COUNT) {
            return PARSE_BAD_ARG;
        }
        cmd.inject = (inject_kind_t)k;
    } else {
        /* ARG_NONE: nothing to do */
    }

    *out = cmd;
    return PARSE_OK;
}

const char *cmd_parse_result_name(parse_result_t r)
{
    switch (r) {
    case PARSE_OK:          return "ok";
    case PARSE_EMPTY:       return "empty";
    case PARSE_BAD_CHAR:    return "bad_char";
    case PARSE_UNKNOWN:     return "unknown_command";
    case PARSE_MISSING_ARG: return "missing_argument";
    case PARSE_EXTRA_ARG:   return "extra_argument";
    case PARSE_BAD_NUMBER:  return "bad_number";
    case PARSE_BAD_ARG:     return "bad_argument";
    case PARSE_TOO_LONG:    return "line_too_long";
    default:                return "unknown";
    }
}

const char *cmd_inject_name(inject_kind_t k)
{
    return ((unsigned)k < (unsigned)INJECT_COUNT) ? k_inject_names[k] : "UNKNOWN";
}
