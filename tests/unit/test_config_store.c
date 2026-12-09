/**
 * @file    test_config_store.c
 * @brief   Unit tests: defaults, validation, CRC, (de)serialisation, save/load (FR-08; TC-16, TC-17).
 */
#include "unity.h"
#include "app_config.h"
#include "config_store.h"

#include <string.h>

/* ---------------------------------------------------------------- RAM storage backend */
#define RAM_SIZE 1024u
static uint8_t ram[RAM_SIZE];
static int erase_count, write_count;
static bool fail_write, corrupt_on_write;

static bool ram_read(uint32_t off, uint8_t *dst, uint32_t len)
{
    if (off + len > RAM_SIZE) return false;
    memcpy(dst, &ram[off], len);
    return true;
}
static bool ram_erase(void) { memset(ram, 0xFF, sizeof ram); erase_count++; return true; }
static bool ram_write(uint32_t off, const uint8_t *src, uint32_t len)
{
    if (fail_write || off + len > RAM_SIZE || (off % 2u) || (len % 2u)) return false;
    memcpy(&ram[off], src, len);
    if (corrupt_on_write) ram[3] ^= 0x01u;
    write_count++;
    return true;
}
static const config_storage_t st = { ram_read, ram_erase, ram_write };

static charger_config_t cfg;

void setUp(void)
{
    memset(ram, 0xFF, sizeof ram);
    erase_count = write_count = 0;
    fail_write = corrupt_on_write = false;
    config_set_defaults(&cfg);
}
void tearDown(void) {}

/* ---------------------------------------------------------------- tests */

void test_crc32_check_value(void)
{
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32_ieee((const uint8_t *)"123456789", 9));
    TEST_ASSERT_EQUAL_HEX32(0x00000000u, crc32_ieee(NULL, 0));
}

void test_defaults_are_valid_and_documented(void)
{
    TEST_ASSERT_EQUAL(CFG_OK, config_validate(&cfg));
    TEST_ASSERT_EQUAL_UINT8(32, cfg.max_current_a);
    TEST_ASSERT_EQUAL_UINT8(16, cfg.current_limit_a);
    TEST_ASSERT_EQUAL_INT32(36000, cfg.oc_trip_ma);
    TEST_ASSERT_EQUAL_INT32(253000, cfg.ov_trip_mv);
    TEST_ASSERT_EQUAL_INT16(700, cfg.ot_trip_dc);
}

void test_validation_boundaries(void)
{
    charger_config_t c;
#define EXPECT(field, val, res) do { c = cfg; c.field = (val); \
        TEST_ASSERT_EQUAL_MESSAGE((res), config_validate(&c), #field "=" #val); } while (0)
    EXPECT(max_current_a, 5, CFG_ERR_RANGE);
    EXPECT(max_current_a, 6, CFG_ERR_RANGE);  /* below current_limit (16) */
    EXPECT(max_current_a, 16, CFG_OK);
    EXPECT(max_current_a, 36, CFG_OK);        /* oc_trip 36000 >= 36 A */
    EXPECT(max_current_a, 37, CFG_ERR_RANGE); /* oc_trip below max current */
    EXPECT(current_limit_a, 5, CFG_ERR_RANGE);
    EXPECT(current_limit_a, 6, CFG_OK);
    EXPECT(current_limit_a, 32, CFG_OK);
    EXPECT(current_limit_a, 33, CFG_ERR_RANGE);
    EXPECT(oc_trip_ma, 31999, CFG_ERR_RANGE);
    EXPECT(oc_trip_ma, 32000, CFG_OK);
    EXPECT(oc_trip_ma, 80000, CFG_OK);
    EXPECT(oc_trip_ma, 80001, CFG_ERR_RANGE);
    EXPECT(ov_trip_mv, 230999, CFG_ERR_RANGE);
    EXPECT(ov_trip_mv, 231000, CFG_OK);
    EXPECT(ov_trip_mv, 300001, CFG_ERR_RANGE);
    EXPECT(ot_trip_dc, 399, CFG_ERR_RANGE);
    EXPECT(ot_trip_dc, 1200, CFG_OK);
    EXPECT(ot_trip_dc, 1201, CFG_ERR_RANGE);
    EXPECT(ot_hyst_dc, 9, CFG_ERR_RANGE);
    EXPECT(ot_hyst_dc, 200, CFG_OK);
    EXPECT(ot_hyst_dc, 201, CFG_ERR_RANGE);
    EXPECT(comm_timeout_ms, 999u, CFG_ERR_RANGE);
    EXPECT(comm_timeout_ms, 60000u, CFG_OK);
    EXPECT(comm_timeout_ms, 60001u, CFG_ERR_RANGE);
    EXPECT(version, 2u, CFG_ERR_VERSION);
#undef EXPECT
}

void test_serialize_roundtrip(void)
{
    uint8_t rec[CONFIG_RECORD_SIZE];
    cfg.current_limit_a = 20;
    cfg.ot_trip_dc = 650;
    config_serialize(&cfg, rec);
    TEST_ASSERT_EQUAL_HEX8('E', rec[0]);
    TEST_ASSERT_EQUAL_HEX8('1', rec[3]);
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_OK, config_deserialize(rec, &out));
    TEST_ASSERT_EQUAL_MEMORY(&cfg, &out, sizeof cfg);
}

void test_TC16_every_single_bit_flip_is_detected(void)
{
    uint8_t rec[CONFIG_RECORD_SIZE];
    config_serialize(&cfg, rec);
    for (uint32_t byte = 0; byte < CONFIG_RECORD_SIZE; byte++) {
        for (unsigned bit = 0; bit < 8u; bit++) {
            uint8_t bad[CONFIG_RECORD_SIZE];
            memcpy(bad, rec, sizeof bad);
            bad[byte] ^= (uint8_t)(1u << bit);
            charger_config_t out;
            memset(&out, 0xAA, sizeof out);
            const cfg_status_t s = config_deserialize(bad, &out);
            TEST_ASSERT_TRUE_MESSAGE(s == CFG_ERR_CRC || s == CFG_ERR_MAGIC, "corruption not detected");
            TEST_ASSERT_EACH_EQUAL_HEX8(0xAA, &out, sizeof out); /* output untouched */
        }
    }
}

void test_TC17_wrong_version_with_valid_crc_rejected(void)
{
    uint8_t rec[CONFIG_RECORD_SIZE];
    config_serialize(&cfg, rec);
    rec[4] = 2u; /* version 2 */
    const uint32_t crc = crc32_ieee(rec, CONFIG_CRC_OFFSET);
    rec[24] = (uint8_t)crc; rec[25] = (uint8_t)(crc >> 8);
    rec[26] = (uint8_t)(crc >> 16); rec[27] = (uint8_t)(crc >> 24);
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_ERR_VERSION, config_deserialize(rec, &out));
}

void test_out_of_range_record_with_valid_crc_rejected(void)
{
    uint8_t rec[CONFIG_RECORD_SIZE];
    config_serialize(&cfg, rec);
    rec[7] = 99u; /* current limit 99 A */
    const uint32_t crc = crc32_ieee(rec, CONFIG_CRC_OFFSET);
    rec[24] = (uint8_t)crc; rec[25] = (uint8_t)(crc >> 8);
    rec[26] = (uint8_t)(crc >> 16); rec[27] = (uint8_t)(crc >> 24);
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_ERR_RANGE, config_deserialize(rec, &out));
}

void test_empty_storage_reported_as_empty(void)
{
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_EMPTY, config_load(&st, &out));
}

void test_bad_magic(void)
{
    uint8_t rec[CONFIG_RECORD_SIZE];
    memset(rec, 0, sizeof rec);
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_ERR_MAGIC, config_deserialize(rec, &out));
}

void test_save_then_load(void)
{
    cfg.current_limit_a = 24;
    TEST_ASSERT_EQUAL(CFG_OK, config_save(&st, &cfg));
    TEST_ASSERT_EQUAL_INT(1, erase_count);
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_OK, config_load(&st, &out));
    TEST_ASSERT_EQUAL_UINT8(24, out.current_limit_a);
}

void test_identical_save_skips_erase(void)
{
    TEST_ASSERT_EQUAL(CFG_OK, config_save(&st, &cfg));
    TEST_ASSERT_EQUAL(CFG_UNCHANGED, config_save(&st, &cfg));
    TEST_ASSERT_EQUAL_INT(1, erase_count);
    TEST_ASSERT_EQUAL_INT(1, write_count);
}

void test_invalid_config_never_saved(void)
{
    cfg.current_limit_a = 50;
    TEST_ASSERT_EQUAL(CFG_ERR_RANGE, config_save(&st, &cfg));
    TEST_ASSERT_EQUAL_INT(0, erase_count);
}

void test_storage_failures_reported(void)
{
    fail_write = true;
    TEST_ASSERT_EQUAL(CFG_ERR_STORAGE, config_save(&st, &cfg));
    fail_write = false;
    corrupt_on_write = true; /* verify-after-write must catch this */
    TEST_ASSERT_EQUAL(CFG_ERR_STORAGE, config_save(&st, &cfg));
    const config_storage_t broken = { NULL, ram_erase, ram_write };
    charger_config_t out;
    TEST_ASSERT_EQUAL(CFG_ERR_STORAGE, config_load(&broken, &out));
    TEST_ASSERT_EQUAL(CFG_ERR_STORAGE, config_save(NULL, &cfg));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc32_check_value);
    RUN_TEST(test_defaults_are_valid_and_documented);
    RUN_TEST(test_validation_boundaries);
    RUN_TEST(test_serialize_roundtrip);
    RUN_TEST(test_TC16_every_single_bit_flip_is_detected);
    RUN_TEST(test_TC17_wrong_version_with_valid_crc_rejected);
    RUN_TEST(test_out_of_range_record_with_valid_crc_rejected);
    RUN_TEST(test_empty_storage_reported_as_empty);
    RUN_TEST(test_bad_magic);
    RUN_TEST(test_save_then_load);
    RUN_TEST(test_identical_save_skips_erase);
    RUN_TEST(test_invalid_config_never_saved);
    RUN_TEST(test_storage_failures_reported);
    return UNITY_END();
}
