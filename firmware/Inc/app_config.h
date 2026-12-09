/**
 * @file    app_config.h
 * @brief   Compile-time constants: timing, buffer sizes, limits and default configuration.
 *
 * Units follow docs/requirements.md section 1.1:
 *   current mA, voltage mV, temperature 0.1 degC ("dc"), time ms.
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/** Firmware version reported at boot and by STATUS. */
#define APP_FW_VERSION              "0.9.0"

/* ------------------------------------------------------------------ timing */
/** SysTick frequency; one tick = 1 ms. */
#define APP_TICK_HZ                 1000u
/** Control cycle: safety -> faults -> state machine -> output (FR-02.3). */
#define APP_CONTROL_PERIOD_MS       10u
/** A control cycle starting later than this after the previous one raises fault 0x07. */
#define APP_LATE_CYCLE_LIMIT_MS     (5u * APP_CONTROL_PERIOD_MS)

/* ------------------------------------------------------------------ buffers */
/** Maximum command length in characters, excluding the line terminator (FR-03.4). */
#define CMD_MAX_LEN                 48u
/** Fault-history ring size (FR-09.2). */
#define FAULT_HISTORY_LEN           16u

/* ------------------------------------------------------------------ current limit */
/** Lowest current limit that can be set, in A (IEC 61851 PWM minimum, used here as a sim limit). */
#define CURRENT_LIMIT_MIN_A         6u
/** Highest value accepted for the configured maximum current, in A. */
#define CURRENT_LIMIT_ABS_MAX_A     63u

/* ------------------------------------------------------------------ sensor plausibility (fault 0x07) */
#define SENSOR_CURRENT_MIN_MA       0
#define SENSOR_CURRENT_MAX_MA       80000
#define SENSOR_VOLTAGE_MIN_MV       0
#define SENSOR_VOLTAGE_MAX_MV       300000
#define SENSOR_TEMP_MIN_DC          (-400)   /* -40.0 degC */
#define SENSOR_TEMP_MAX_DC          1500     /* 150.0 degC */

/* ------------------------------------------------------------------ simulated nominal values */
#define SIM_NOMINAL_VOLTAGE_MV      230000
#define SIM_NOMINAL_TEMP_DC         250      /* 25.0 degC */

/* ------------------------------------------------------------------ default configuration */
#define CFG_DEFAULT_MAX_CURRENT_A   32u
#define CFG_DEFAULT_CURRENT_LIMIT_A 16u
#define CFG_DEFAULT_OC_TRIP_MA      36000
#define CFG_DEFAULT_OV_TRIP_MV      253000   /* 230 V + 10 % */
#define CFG_DEFAULT_OT_TRIP_DC      700      /* 70.0 degC */
#define CFG_DEFAULT_OT_HYST_DC      50       /* 5.0 degC */
#define CFG_DEFAULT_COMM_TIMEOUT_MS 30000u

#endif /* APP_CONFIG_H */
