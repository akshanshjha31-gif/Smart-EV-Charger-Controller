/**
 * @file    session_manager.h
 * @brief   Charging session bookkeeping (FR-07). Portable C99.
 *
 * A session starts on READY -> CHARGING and ends when CHARGING is left.
 * "Completed" sessions are those ended by a user STOP; "total" counts every session.
 * All durations use unsigned modular arithmetic, so they are correct across tick rollover.
 */
#ifndef SESSION_MANAGER_H
#define SESSION_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SESSION_END_NONE = 0,   /**< no session has ended yet */
    SESSION_END_USER_STOP,
    SESSION_END_DISCONNECTED,
    SESSION_END_FAULT
} session_end_reason_t;

typedef struct {
    bool                 active;
    uint32_t             start_ms;
    uint32_t             stop_ms;
    uint32_t             completed_count;
    uint32_t             total_count;
    session_end_reason_t last_reason;
} session_t;

void session_init(session_t *s);

/** @return false (and no change) if a session is already active. */
bool session_start(session_t *s, uint32_t now_ms);

/** @return false (and no change) if no session is active or the reason is NONE/invalid. */
bool session_stop(session_t *s, uint32_t now_ms, session_end_reason_t reason);

bool session_active(const session_t *s);

/** Active: time since start. Ended: duration of the last session. Never started: 0. */
uint32_t session_elapsed_ms(const session_t *s, uint32_t now_ms);

const char *session_end_reason_name(session_end_reason_t r);

#endif /* SESSION_MANAGER_H */
