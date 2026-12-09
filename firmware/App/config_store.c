/**
 * @file    config_store.c
 * @brief   Configuration defaults, validation, CRC-32 and persistence.
 */
#include "config_store.h"

#include <string.h>

#include "app_config.h"

/* ---------------------------------------------------------------- defaults & validation */

void config_set_defaults(charger_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }
    cfg->version         = (uint16_t)CONFIG_VERSION;
    cfg->max_current_a   = (uint8_t)CFG_DEFAULT_MAX_CURRENT_A;
    cfg->current_limit_a = (uint8_t)CFG_DEFAULT_CURRENT_LIMIT_A;
    cfg->oc_trip_ma      = CFG_DEFAULT_OC_TRIP_MA;
    cfg->ov_trip_mv      = CFG_DEFAULT_OV_TRIP_MV;
    cfg->ot_trip_dc      = (int16_t)CFG_DEFAULT_OT_TRIP_DC;
    cfg->ot_hyst_dc      = (int16_t)CFG_DEFAULT_OT_HYST_DC;
    cfg->comm_timeout_ms = CFG_DEFAULT_COMM_TIMEOUT_MS;
}

/* Valid ranges: docs/requirements.md section 1.2 */
#define CFG_OV_TRIP_MIN_MV      231000
#define CFG_OV_TRIP_MAX_MV      SENSOR_VOLTAGE_MAX_MV
#define CFG_OC_TRIP_MAX_MA      SENSOR_CURRENT_MAX_MA
#define CFG_OT_TRIP_MIN_DC      400
#define CFG_OT_TRIP_MAX_DC      1200
#define CFG_OT_HYST_MIN_DC      10
#define CFG_OT_HYST_MAX_DC      200
#define CFG_COMM_TIMEOUT_MIN_MS 1000u
#define CFG_COMM_TIMEOUT_MAX_MS 60000u

cfg_status_t config_validate(const charger_config_t *cfg)
{
    if (cfg == NULL) {
        return CFG_ERR_RANGE;
    }
    if (cfg->version != CONFIG_VERSION) {
        return CFG_ERR_VERSION;
    }
    const bool ok =
        (cfg->max_current_a >= CURRENT_LIMIT_MIN_A) &&
        (cfg->max_current_a <= CURRENT_LIMIT_ABS_MAX_A) &&
        (cfg->current_limit_a >= CURRENT_LIMIT_MIN_A) &&
        (cfg->current_limit_a <= cfg->max_current_a) &&
        (cfg->oc_trip_ma >= (int32_t)cfg->max_current_a * 1000) &&
        (cfg->oc_trip_ma <= CFG_OC_TRIP_MAX_MA) &&
        (cfg->ov_trip_mv >= CFG_OV_TRIP_MIN_MV) &&
        (cfg->ov_trip_mv <= CFG_OV_TRIP_MAX_MV) &&
        (cfg->ot_trip_dc >= CFG_OT_TRIP_MIN_DC) &&
        (cfg->ot_trip_dc <= CFG_OT_TRIP_MAX_DC) &&
        (cfg->ot_hyst_dc >= CFG_OT_HYST_MIN_DC) &&
        (cfg->ot_hyst_dc <= CFG_OT_HYST_MAX_DC) &&
        (cfg->comm_timeout_ms >= CFG_COMM_TIMEOUT_MIN_MS) &&
        (cfg->comm_timeout_ms <= CFG_COMM_TIMEOUT_MAX_MS);
    return ok ? CFG_OK : CFG_ERR_RANGE;
}

/* ---------------------------------------------------------------- CRC-32 */

uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
    /* Bitwise implementation: small code, no 1 KB table in Flash. Speed is irrelevant
     * for a 24-byte record. Check value for "123456789" is 0xCBF43926. */
    uint32_t crc = 0xFFFFFFFFu;
    if (data == NULL) {
        len = 0u;
    }
    for (size_t i = 0u; i < len; i++) {
        crc ^= data[i];
        for (unsigned b = 0u; b < 8u; b++) {
            const uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

/* ---------------------------------------------------------------- (de)serialisation */

static void put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t get_u16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)(p[1] << 8)); }
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void config_serialize(const charger_config_t *cfg, uint8_t *out)
{
    if ((cfg == NULL) || (out == NULL)) {
        return;
    }
    put_u32(&out[0],  CONFIG_MAGIC);
    put_u16(&out[4],  cfg->version);
    out[6] = cfg->max_current_a;
    out[7] = cfg->current_limit_a;
    put_u32(&out[8],  (uint32_t)cfg->oc_trip_ma);
    put_u32(&out[12], (uint32_t)cfg->ov_trip_mv);
    put_u16(&out[16], (uint16_t)cfg->ot_trip_dc);
    put_u16(&out[18], (uint16_t)cfg->ot_hyst_dc);
    put_u32(&out[20], cfg->comm_timeout_ms);
    put_u32(&out[CONFIG_CRC_OFFSET], crc32_ieee(out, CONFIG_CRC_OFFSET));
}

cfg_status_t config_deserialize(const uint8_t *in, charger_config_t *cfg)
{
    if ((in == NULL) || (cfg == NULL)) {
        return CFG_ERR_STORAGE;
    }

    bool all_erased = true;
    for (uint32_t i = 0u; i < CONFIG_RECORD_SIZE; i++) {
        if (in[i] != 0xFFu) {
            all_erased = false;
            break;
        }
    }
    if (all_erased) {
        return CFG_EMPTY;
    }
    if (get_u32(&in[0]) != CONFIG_MAGIC) {
        return CFG_ERR_MAGIC;
    }
    if (get_u32(&in[CONFIG_CRC_OFFSET]) != crc32_ieee(in, CONFIG_CRC_OFFSET)) {
        return CFG_ERR_CRC;
    }

    charger_config_t tmp;
    tmp.version         = get_u16(&in[4]);
    tmp.max_current_a   = in[6];
    tmp.current_limit_a = in[7];
    tmp.oc_trip_ma      = (int32_t)get_u32(&in[8]);
    tmp.ov_trip_mv      = (int32_t)get_u32(&in[12]);
    tmp.ot_trip_dc      = (int16_t)get_u16(&in[16]);
    tmp.ot_hyst_dc      = (int16_t)get_u16(&in[18]);
    tmp.comm_timeout_ms = get_u32(&in[20]);

    const cfg_status_t v = config_validate(&tmp); /* version first, then ranges */
    if (v != CFG_OK) {
        return v;
    }
    *cfg = tmp;
    return CFG_OK;
}

/* ---------------------------------------------------------------- persistence */

static bool storage_ok(const config_storage_t *st)
{
    return (st != NULL) && (st->read != NULL) && (st->erase != NULL) && (st->write != NULL);
}

cfg_status_t config_load(const config_storage_t *st, charger_config_t *cfg)
{
    uint8_t rec[CONFIG_RECORD_SIZE];
    if (!storage_ok(st) || (cfg == NULL) || !st->read(0u, rec, CONFIG_RECORD_SIZE)) {
        return CFG_ERR_STORAGE;
    }
    return config_deserialize(rec, cfg);
}

cfg_status_t config_save(const config_storage_t *st, const charger_config_t *cfg)
{
    if (!storage_ok(st) || (cfg == NULL)) {
        return CFG_ERR_STORAGE;
    }
    const cfg_status_t v = config_validate(cfg);
    if (v != CFG_OK) {
        return v; /* never persist an invalid configuration */
    }

    uint8_t rec[CONFIG_RECORD_SIZE];
    uint8_t chk[CONFIG_RECORD_SIZE];
    config_serialize(cfg, rec);

    if (st->read(0u, chk, CONFIG_RECORD_SIZE) && (memcmp(rec, chk, CONFIG_RECORD_SIZE) == 0)) {
        return CFG_UNCHANGED; /* avoid an unnecessary erase cycle */
    }
    if (!st->erase() || !st->write(0u, rec, CONFIG_RECORD_SIZE)) {
        return CFG_ERR_STORAGE;
    }
    if (!st->read(0u, chk, CONFIG_RECORD_SIZE) || (memcmp(rec, chk, CONFIG_RECORD_SIZE) != 0)) {
        return CFG_ERR_STORAGE; /* verify after write */
    }
    return CFG_OK;
}

const char *config_status_name(cfg_status_t s)
{
    switch (s) {
    case CFG_OK:          return "ok";
    case CFG_UNCHANGED:   return "unchanged";
    case CFG_EMPTY:       return "empty";
    case CFG_ERR_MAGIC:   return "bad_magic";
    case CFG_ERR_CRC:     return "bad_crc";
    case CFG_ERR_VERSION: return "bad_version";
    case CFG_ERR_RANGE:   return "out_of_range";
    case CFG_ERR_STORAGE: return "storage_error";
    default:              return "unknown";
    }
}
