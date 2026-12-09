/**
 * @file    fault_manager.c
 * @brief   Fault latching, recovery and bounded fault history.
 */
#include "fault_manager.h"

#include <stddef.h>
#include <string.h>

static bool code_valid(fault_code_t code)
{
    return (code > FAULT_NONE) && (code <= FAULT_CODE_MAX);
}

static void history_push(fault_mgr_t *fm, fault_code_t code, fault_event_type_t type,
                         uint32_t now_ms)
{
    /* Ring buffer: when full, the oldest record is overwritten. history_head is kept
     * strictly below FAULT_HISTORY_LEN, so a write can never leave the array. */
    fault_record_t *r = &fm->history[fm->history_head];
    r->uptime_ms = now_ms;
    r->code      = code;
    r->type      = type;
    fm->history_head = (fm->history_head + 1u) % FAULT_HISTORY_LEN;
    if (fm->history_count < FAULT_HISTORY_LEN) {
        fm->history_count++;
    }
    fm->history_total++;
}

static void latch(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms)
{
    const fault_mask_t bit = FAULT_BIT(code);
    if ((fm->latched & bit) == 0u) {
        fm->latched = (fault_mask_t)(fm->latched | bit);
        fm->fault_count++;
        history_push(fm, code, FAULT_EVT_RAISED, now_ms);
    }
}

void fault_mgr_init(fault_mgr_t *fm)
{
    if (fm != NULL) {
        memset(fm, 0, sizeof *fm);
    }
}

void fault_mgr_set_cause(fault_mgr_t *fm, fault_code_t code, bool active, uint32_t now_ms)
{
    if ((fm == NULL) || !code_valid(code)) {
        return;
    }
    const fault_mask_t bit = FAULT_BIT(code);
    if (active) {
        fm->causes = (fault_mask_t)(fm->causes | bit);
        latch(fm, code, now_ms); /* no-op if already latched */
    } else {
        fm->causes = (fault_mask_t)(fm->causes & (fault_mask_t)~bit);
    }
}

void fault_mgr_latch(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms)
{
    if ((fm != NULL) && code_valid(code)) {
        latch(fm, code, now_ms);
    }
}

void fault_mgr_log(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms)
{
    if ((fm != NULL) && code_valid(code)) {
        history_push(fm, code, FAULT_EVT_LOGGED, now_ms);
    }
}

bool fault_mgr_clear(fault_mgr_t *fm, uint32_t now_ms)
{
    if (fm == NULL) {
        return false;
    }
    if (fm->causes != 0u) {
        return false; /* FR-01.7: never clear while a cause is present */
    }
    for (unsigned c = 1u; c <= (unsigned)FAULT_CODE_MAX; c++) {
        if ((fm->latched & FAULT_BIT(c)) != 0u) {
            history_push(fm, (fault_code_t)c, FAULT_EVT_CLEARED, now_ms);
        }
    }
    fm->latched = 0u;
    return true;
}

bool fault_mgr_any_cause(const fault_mgr_t *fm)
{
    return (fm == NULL) || (fm->causes != 0u); /* fail-safe: no manager => assume fault */
}

bool fault_mgr_any_latched(const fault_mgr_t *fm)
{
    return (fm == NULL) || (fm->latched != 0u);
}

fault_mask_t fault_mgr_causes(const fault_mgr_t *fm)  { return (fm != NULL) ? fm->causes : 0u; }
fault_mask_t fault_mgr_latched(const fault_mgr_t *fm) { return (fm != NULL) ? fm->latched : 0u; }

fault_code_t fault_mgr_active_code(const fault_mgr_t *fm)
{
    if (fm != NULL) {
        for (unsigned c = 1u; c <= (unsigned)FAULT_CODE_MAX; c++) {
            if ((fm->latched & FAULT_BIT(c)) != 0u) {
                return (fault_code_t)c;
            }
        }
    }
    return FAULT_NONE;
}

uint32_t fault_mgr_history_count(const fault_mgr_t *fm)
{
    return (fm != NULL) ? fm->history_count : 0u;
}

bool fault_mgr_history_get(const fault_mgr_t *fm, uint32_t index, fault_record_t *out)
{
    const uint32_t count = fault_mgr_history_count(fm);
    if ((out == NULL) || (index >= count)) {
        return false;
    }
    /* Oldest held record sits 'count' slots behind the head. Adding LEN before
     * subtracting keeps the arithmetic non-negative. */
    const uint32_t slot = (fm->history_head + FAULT_HISTORY_LEN - count + index) % FAULT_HISTORY_LEN;
    *out = fm->history[slot];
    return true;
}

const char *fault_code_name(fault_code_t code)
{
    switch (code) {
    case FAULT_NONE:           return "NONE";
    case FAULT_OVERCURRENT:    return "OVERCURRENT";
    case FAULT_OVERTEMP:       return "OVERTEMP";
    case FAULT_OVERVOLTAGE:    return "OVERVOLTAGE";
    case FAULT_EMERGENCY_STOP: return "EMERGENCY_STOP";
    case FAULT_COMM_TIMEOUT:   return "COMM_TIMEOUT";
    case FAULT_CONFIG_CRC:     return "CONFIG_CRC";
    case FAULT_INTERNAL:       return "INTERNAL";
    default:                   return "UNKNOWN";
    }
}
