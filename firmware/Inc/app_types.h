/**
 * @file    app_types.h
 * @brief   Types shared by several application modules. Portable C99.
 */
#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/** Project-defined fault codes (FR-05, docs/requirements.md section 3). */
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

/** One bit per fault code: bit n set => fault code n. Bit 0 is unused. */
typedef uint16_t fault_mask_t;
#define FAULT_BIT(code) ((fault_mask_t)(1u << (unsigned)(code)))

/** Simulated fault injections (INJECT command). */
typedef enum {
    INJECT_OVERCURRENT = 0,
    INJECT_OVERTEMP,
    INJECT_OVERVOLTAGE,
    INJECT_EMERGENCY_STOP,
    INJECT_CLEAR,          /**< return all simulated values to nominal, release e-stop */
    INJECT_COUNT
} inject_kind_t;

/** One sensor sample in internal units (docs/requirements.md section 1.1). */
typedef struct {
    int32_t current_ma;
    int32_t voltage_mv;
    int16_t temp_dc;       /**< 0.1 degC */
    bool    estop_active;  /**< true = emergency stop pressed */
    bool    valid;         /**< false = backend could not produce a reading */
} sensor_reading_t;

/** Trip thresholds used by the safety monitor (taken from the active configuration). */
typedef struct {
    int32_t oc_trip_ma;
    int32_t ov_trip_mv;
    int16_t ot_trip_dc;
    int16_t ot_hyst_dc;
} safety_limits_t;

/**
 * Milliseconds elapsed since @p since. Correct across the 2^32 ms tick rollover
 * because unsigned subtraction is modulo 2^32 (valid for intervals < 49.7 days).
 */
static inline uint32_t elapsed_ms(uint32_t now, uint32_t since)
{
    return (uint32_t)(now - since);
}

#endif /* APP_TYPES_H */
