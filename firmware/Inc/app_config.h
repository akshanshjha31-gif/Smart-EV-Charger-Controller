/*
 * app_config.h - compile-time constants for the charger application.
 *
 * Internal units, used everywhere in the application:
 *   current mA, voltage mV, temperature 0.1 degC ("deci_c", 250 = 25.0 degC), time ms.
 * Integers only: the Cortex-M3 has no FPU, and fixed units keep the comparisons exact.
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#define APP_FW_VERSION              "0.9.0"

/* Scheduling */
#define APP_CONTROL_PERIOD_MS       10u
/* A control cycle that starts later than this means the safety checks did not run
 * on time, which is itself treated as a fault (0x07). */
#define APP_LATE_CYCLE_LIMIT_MS     (5u * APP_CONTROL_PERIOD_MS)

/* Command line length, excluding CR/LF. Longer lines are discarded. */
#define CMD_MAX_LEN                 48u
#define FAULT_HISTORY_LEN           16u

/* Current limit range in A. 6 A is the lowest current IEC 61851 PWM can signal. */
#define CURRENT_LIMIT_MIN_A         6u
#define CURRENT_LIMIT_ABS_MAX_A     63u

/* Plausible sensor ranges. A reading outside these is a sensor fault, not a trip. */
#define SENSOR_CURRENT_MIN_MA       0
#define SENSOR_CURRENT_MAX_MA       80000
#define SENSOR_VOLTAGE_MIN_MV       0
#define SENSOR_VOLTAGE_MAX_MV       300000
#define SENSOR_TEMP_MIN_DECI_C      (-400)
#define SENSOR_TEMP_MAX_DECI_C      1500

/* Values the simulated sensors report when nothing is injected */
#define SIM_NOMINAL_VOLTAGE_MV      230000
#define SIM_NOMINAL_TEMP_DECI_C     250

/* Factory defaults, used when no valid configuration is stored */
#define CFG_DEFAULT_MAX_CURRENT_A   32u
#define CFG_DEFAULT_CURRENT_LIMIT_A 16u
#define CFG_DEFAULT_OC_TRIP_MA      36000       /* max current + ~12 % */
#define CFG_DEFAULT_OV_TRIP_MV      253000      /* 230 V + 10 % */
#define CFG_DEFAULT_OT_TRIP_DECI_C  700         /* 70.0 degC */
#define CFG_DEFAULT_OT_HYST_DECI_C  50          /* releases at 65.0 degC */
#define CFG_DEFAULT_COMM_TIMEOUT_MS 30000u

#endif /* APP_CONFIG_H */
