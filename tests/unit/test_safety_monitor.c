/**
 * @file    test_safety_monitor.c
 * @brief   Unit tests: limit checks at threshold-1/threshold/threshold+1 (FR-04.4),
 *          plausibility (fault 0x07) and the comm watchdog (FR-10; TC-07..10, TC-15, TC-20).
 */
#include "unity.h"
#include "app_config.h"
#include "safety_monitor.h"

static safety_monitor_t mon;
static safety_limits_t lim;
static sensor_reading_t nominal;

void setUp(void)
{
    safety_monitor_init(&mon);
    lim.oc_trip_ma = CFG_DEFAULT_OC_TRIP_MA;
    lim.ov_trip_mv = CFG_DEFAULT_OV_TRIP_MV;
    lim.ot_trip_dc = CFG_DEFAULT_OT_TRIP_DC;
    lim.ot_hyst_dc = CFG_DEFAULT_OT_HYST_DC;
    nominal.current_ma   = 16000;
    nominal.voltage_mv   = SIM_NOMINAL_VOLTAGE_MV;
    nominal.temp_dc      = SIM_NOMINAL_TEMP_DC;
    nominal.estop_active = false;
    nominal.valid        = true;
}
void tearDown(void) {}

static fault_mask_t eval(sensor_reading_t r) { return safety_monitor_evaluate(&mon, &r, &lim); }

void test_nominal_reading_has_no_causes(void)
{
    TEST_ASSERT_EQUAL_HEX16(0, eval(nominal));
}

void test_TC07_overcurrent_threshold_boundaries(void)
{
    sensor_reading_t r = nominal;
    r.current_ma = lim.oc_trip_ma - 1; TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.current_ma = lim.oc_trip_ma;     TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.current_ma = lim.oc_trip_ma + 1; TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_OVERCURRENT), eval(r));
}

void test_TC09_overvoltage_threshold_boundaries(void)
{
    sensor_reading_t r = nominal;
    r.voltage_mv = lim.ov_trip_mv - 1; TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.voltage_mv = lim.ov_trip_mv;     TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.voltage_mv = lim.ov_trip_mv + 1; TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_OVERVOLTAGE), eval(r));
}

void test_TC08_overtemp_threshold_boundaries(void)
{
    sensor_reading_t r = nominal;
    r.temp_dc = (int16_t)(lim.ot_trip_dc - 1); TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.temp_dc = lim.ot_trip_dc;                TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.temp_dc = (int16_t)(lim.ot_trip_dc + 1); TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_OVERTEMP), eval(r));
}

void test_overtemp_hysteresis_release_boundaries(void)
{
    sensor_reading_t r = nominal;
    const int16_t release = (int16_t)(lim.ot_trip_dc - lim.ot_hyst_dc);
    r.temp_dc = (int16_t)(lim.ot_trip_dc + 1); TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_OVERTEMP), eval(r));
    r.temp_dc = lim.ot_trip_dc;                TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_OVERTEMP), eval(r));
    r.temp_dc = (int16_t)(release + 1);        TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_OVERTEMP), eval(r));
    r.temp_dc = release;                       TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.temp_dc = (int16_t)(release + 1);        TEST_ASSERT_EQUAL_HEX16(0, eval(r)); /* stays released */
}

void test_TC10_emergency_stop(void)
{
    sensor_reading_t r = nominal;
    r.estop_active = true;
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_EMERGENCY_STOP), eval(r));
}

void test_multiple_causes_reported_together(void)
{
    sensor_reading_t r = nominal;
    r.current_ma = lim.oc_trip_ma + 1;
    r.voltage_mv = lim.ov_trip_mv + 1;
    r.estop_active = true;
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(1) | FAULT_BIT(3) | FAULT_BIT(4), eval(r));
}

void test_invalid_reading_gives_internal_fault_only(void)
{
    sensor_reading_t r = nominal;
    r.valid = false;
    r.current_ma = lim.oc_trip_ma + 1; /* untrusted value must not be interpreted */
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
}

void test_plausibility_range_boundaries(void)
{
    sensor_reading_t r = nominal;
    lim.oc_trip_ma = SENSOR_CURRENT_MAX_MA; /* keep OC out of the way */
    lim.ov_trip_mv = SENSOR_VOLTAGE_MAX_MV;
    lim.ot_trip_dc = SENSOR_TEMP_MAX_DC;

    r.current_ma = SENSOR_CURRENT_MAX_MA;     TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.current_ma = SENSOR_CURRENT_MAX_MA + 1; TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
    r.current_ma = -1;                        TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
    r = nominal;
    r.voltage_mv = SENSOR_VOLTAGE_MAX_MV + 1; TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
    r.voltage_mv = -1;                        TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
    r = nominal;
    r.temp_dc = SENSOR_TEMP_MIN_DC;               TEST_ASSERT_EQUAL_HEX16(0, eval(r));
    r.temp_dc = (int16_t)(SENSOR_TEMP_MIN_DC - 1); TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
    r.temp_dc = (int16_t)(SENSOR_TEMP_MAX_DC + 1); TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), eval(r));
}

void test_null_arguments_fail_safe(void)
{
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), safety_monitor_evaluate(&mon, NULL, &lim));
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), safety_monitor_evaluate(&mon, &nominal, NULL));
    TEST_ASSERT_EQUAL_HEX16(FAULT_BIT(FAULT_INTERNAL), safety_monitor_evaluate(NULL, &nominal, &lim));
}

/* ---------------------------------------------------------------- comm watchdog */

void test_TC15_watchdog_expires_at_timeout(void)
{
    comm_watchdog_t wd;
    comm_wd_init(&wd);
    TEST_ASSERT_FALSE(comm_wd_expired(&wd, 1000000u, 1000u)); /* disarmed: never expires */

    comm_wd_arm(&wd, 5000u);
    TEST_ASSERT_FALSE(comm_wd_expired(&wd, 5999u, 1000u));
    TEST_ASSERT_TRUE(comm_wd_expired(&wd, 6000u, 1000u));
}

void test_watchdog_refresh_extends_and_disarm_stops(void)
{
    comm_watchdog_t wd;
    comm_wd_init(&wd);
    comm_wd_arm(&wd, 0u);
    comm_wd_refresh(&wd, 900u);
    TEST_ASSERT_FALSE(comm_wd_expired(&wd, 1899u, 1000u));
    TEST_ASSERT_TRUE(comm_wd_expired(&wd, 1900u, 1000u));
    comm_wd_disarm(&wd);
    TEST_ASSERT_FALSE(comm_wd_expired(&wd, 99999u, 1000u));
    comm_wd_refresh(&wd, 100000u); /* ignored while disarmed */
    TEST_ASSERT_FALSE(wd.armed);
}

void test_TC20_watchdog_across_tick_rollover(void)
{
    comm_watchdog_t wd;
    comm_wd_init(&wd);
    comm_wd_arm(&wd, 0xFFFFFF00u);                       /* 256 ms before wrap */
    TEST_ASSERT_FALSE(comm_wd_expired(&wd, 0x000002E7u, 1000u)); /* 999 ms elapsed */
    TEST_ASSERT_TRUE(comm_wd_expired(&wd, 0x000002E8u, 1000u));  /* 1000 ms elapsed */
}

void test_TC20_elapsed_ms_rollover(void)
{
    TEST_ASSERT_EQUAL_UINT32(10u, elapsed_ms(5u, 0xFFFFFFFBu));
    TEST_ASSERT_EQUAL_UINT32(0u, elapsed_ms(123u, 123u));
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, elapsed_ms(0u, 1u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nominal_reading_has_no_causes);
    RUN_TEST(test_TC07_overcurrent_threshold_boundaries);
    RUN_TEST(test_TC09_overvoltage_threshold_boundaries);
    RUN_TEST(test_TC08_overtemp_threshold_boundaries);
    RUN_TEST(test_overtemp_hysteresis_release_boundaries);
    RUN_TEST(test_TC10_emergency_stop);
    RUN_TEST(test_multiple_causes_reported_together);
    RUN_TEST(test_invalid_reading_gives_internal_fault_only);
    RUN_TEST(test_plausibility_range_boundaries);
    RUN_TEST(test_null_arguments_fail_safe);
    RUN_TEST(test_TC15_watchdog_expires_at_timeout);
    RUN_TEST(test_watchdog_refresh_extends_and_disarm_stops);
    RUN_TEST(test_TC20_watchdog_across_tick_rollover);
    RUN_TEST(test_TC20_elapsed_ms_rollover);
    return UNITY_END();
}
