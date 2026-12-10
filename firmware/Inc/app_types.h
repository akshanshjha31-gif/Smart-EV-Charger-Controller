/*
 * app_types.h - types shared by several application modules.
 */
#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FAULT_NONE           = 0x00,
    FAULT_OVERCURRENT    = 0x01,
    FAULT_OVERTEMP       = 0x02,
    FAULT_OVERVOLTAGE    = 0x03,
    FAULT_EMERGENCY_STOP = 0x04,
    FAULT_COMM_TIMEOUT   = 0x05,
    FAULT_CONFIG_CRC     = 0x06,
    FAULT_INTERNAL       = 0x07,
    FAULT_CODE_MAX       = 0x07
} fault_code_t;

/* One bit per fault code, bit n = code n (bit 0 unused). */
typedef uint16_t fault_mask_t;
#define FAULT_BIT(code) ((fault_mask_t)(1u << (unsigned)(code)))

/* What the INJECT command can simulate. */
typedef enum {
    INJECT_OVERCURRENT = 0,
    INJECT_OVERTEMP,
    INJECT_OVERVOLTAGE,
    INJECT_EMERGENCY_STOP,
    INJECT_CLEAR,           /* back to nominal values, e-stop released */
    INJECT_COUNT
} inject_kind_t;

typedef struct {
    int32_t current_ma;
    int32_t voltage_mv;
    int16_t temp_deci_c;
    bool    estop_active;
    bool    valid;          /* false: the backend could not take a sample */
} sensor_reading_t;

typedef struct {
    int32_t oc_trip_ma;
    int32_t ov_trip_mv;
    int16_t ot_trip_deci_c;
    int16_t ot_hyst_deci_c;
} safety_limits_t;

/*
 * Time since 'since' on the free-running 32-bit ms tick. Unsigned subtraction is
 * modulo 2^32, so the result stays correct when the tick wraps (after 49.7 days),
 * as long as the interval itself is shorter than that.
 */
static inline uint32_t elapsed_ms(uint32_t now, uint32_t since)
{
    return now - since;
}

#endif /* APP_TYPES_H */
