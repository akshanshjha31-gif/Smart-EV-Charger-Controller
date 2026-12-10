/*
 * command_parser.c - UART line assembly and command parsing.
 */
#include "command_parser.h"

#include <stddef.h>
#include <string.h>

#define ASCII_BACKSPACE 0x08
#define ASCII_DEL       0x7F

void line_asm_init(line_asm_t *la)
{
    la->len = 0u;
    la->overflow = false;
    la->buf[0] = '\0';
}

line_status_t line_asm_push(line_asm_t *la, char c)
{
    if ((c == '\r') || (c == '\n')) {
        line_status_t status = LINE_NONE;

        if (la->overflow) {
            status = LINE_OVERFLOW;
        } else if (la->len > 0u) {      /* the LF of a CRLF pair gives an empty line */
            la->buf[la->len] = '\0';
            status = LINE_READY;
        }
        la->len = 0u;
        la->overflow = false;
        return status;
    }

    if (la->overflow) {
        return LINE_NONE;               /* dropping the rest of an over-long line */
    }

    if ((c == ASCII_BACKSPACE) || (c == ASCII_DEL)) {
        if (la->len > 0u) {
            la->len--;
        }
        return LINE_NONE;
    }

    if (la->len >= CMD_MAX_LEN) {
        la->overflow = true;
        return LINE_NONE;
    }

    la->buf[la->len++] = c;
    return LINE_NONE;
}

typedef enum { ARG_NONE = 0, ARG_NUMBER, ARG_INJECT } arg_type_t;

typedef struct {
    const char *name;
    cmd_id_t    id;
    arg_type_t  arg;
} cmd_def_t;

static const cmd_def_t commands[] = {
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

#define NUM_COMMANDS (sizeof(commands) / sizeof(commands[0]))

static const char *const inject_names[INJECT_COUNT] = {
    "OVERCURRENT", "OVERTEMP", "OVERVOLTAGE", "EMERGENCY_STOP", "CLEAR"
};

/* Command + one argument, plus one more slot to detect an unexpected extra argument. */
#define MAX_TOKENS 3u

static bool is_blank(char c)
{
    return (c == ' ') || (c == '\t');
}

static char to_upper(char c)
{
    return ((c >= 'a') && (c <= 'z')) ? (char)(c - 'a' + 'A') : c;
}

/*
 * Split buf into at most MAX_TOKENS words, in place: the blanks after each word are
 * overwritten with NUL. Returns the number of words found.
 */
static uint32_t split_words(char *buf, const char *words[MAX_TOKENS])
{
    uint32_t count = 0u;
    char *p = buf;

    while (count < MAX_TOKENS) {
        while (is_blank(*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        words[count++] = p;
        while ((*p != '\0') && !is_blank(*p)) {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }
    return count;
}

static parse_result_t parse_number(const char *text, uint32_t *out)
{
    uint32_t value = 0u;
    uint32_t digits = 0u;

    for (; *text != '\0'; text++) {
        if ((*text < '0') || (*text > '9')) {
            return PARSE_BAD_NUMBER;    /* no sign, decimal point or hex */
        }
        if (++digits > CMD_MAX_NUMBER_DIGITS) {
            return PARSE_BAD_NUMBER;
        }
        value = (value * 10u) + (uint32_t)(*text - '0');
    }
    if (digits == 0u) {
        return PARSE_BAD_NUMBER;
    }
    *out = value;
    return PARSE_OK;
}

static const cmd_def_t *find_command(const char *name)
{
    for (size_t i = 0u; i < NUM_COMMANDS; i++) {
        if (strcmp(name, commands[i].name) == 0) {
            return &commands[i];
        }
    }
    return NULL;
}

parse_result_t cmd_parse(const char *line, command_t *out)
{
    /* Work on an upper-case copy so the caller's line is left untouched. */
    char work[CMD_MAX_LEN + 1u];
    size_t len = 0u;

    for (; line[len] != '\0'; len++) {
        const char c = line[len];

        if (len >= CMD_MAX_LEN) {
            return PARSE_TOO_LONG;
        }
        if (!is_blank(c) && ((c < '!') || (c > '~'))) {
            return PARSE_BAD_CHAR;
        }
        work[len] = to_upper(c);
    }
    work[len] = '\0';

    const char *words[MAX_TOKENS];
    const uint32_t num_words = split_words(work, words);
    if (num_words == 0u) {
        return PARSE_EMPTY;
    }

    const cmd_def_t *def = find_command(words[0]);
    if (def == NULL) {
        return PARSE_UNKNOWN;
    }

    const uint32_t expected = (def->arg == ARG_NONE) ? 1u : 2u;
    if (num_words < expected) {
        return PARSE_MISSING_ARG;
    }
    if (num_words > expected) {
        return PARSE_EXTRA_ARG;
    }

    command_t cmd = { def->id, 0u, INJECT_CLEAR };

    if (def->arg == ARG_NUMBER) {
        const parse_result_t result = parse_number(words[1], &cmd.value);
        if (result != PARSE_OK) {
            return result;
        }
    } else if (def->arg == ARG_INJECT) {
        unsigned kind = 0u;
        while ((kind < INJECT_COUNT) && (strcmp(words[1], inject_names[kind]) != 0)) {
            kind++;
        }
        if (kind == INJECT_COUNT) {
            return PARSE_BAD_ARG;
        }
        cmd.inject = (inject_kind_t)kind;
    }

    *out = cmd;
    return PARSE_OK;
}

const char *cmd_parse_result_name(parse_result_t result)
{
    switch (result) {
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

const char *cmd_inject_name(inject_kind_t kind)
{
    return ((unsigned)kind < INJECT_COUNT) ? inject_names[kind] : "UNKNOWN";
}
