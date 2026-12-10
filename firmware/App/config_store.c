/*
 * config_store.c - charger configuration: defaults, validation and storage.
 */
#include "config_store.h"

#include <string.h>

#include "app_config.h"

/* Accepted ranges (docs/requirements.md, section 1.2) */
#define OV_TRIP_MIN_MV          231000      /* must be above nominal 230 V */
#define OV_TRIP_MAX_MV          SENSOR_VOLTAGE_MAX_MV
#define OC_TRIP_MAX_MA          SENSOR_CURRENT_MAX_MA
#define OT_TRIP_MIN_DECI_C      400
#define OT_TRIP_MAX_DECI_C      1200
#define OT_HYST_MIN_DECI_C      10
#define OT_HYST_MAX_DECI_C      200
#define COMM_TIMEOUT_MIN_MS     1000u
#define COMM_TIMEOUT_MAX_MS     60000u

#define CRC32_POLY_REFLECTED    0xEDB88320u

void config_set_defaults(charger_config_t *cfg)
{
    cfg->version         = CONFIG_VERSION;
    cfg->max_current_a   = CFG_DEFAULT_MAX_CURRENT_A;
    cfg->current_limit_a = CFG_DEFAULT_CURRENT_LIMIT_A;
    cfg->oc_trip_ma      = CFG_DEFAULT_OC_TRIP_MA;
    cfg->ov_trip_mv      = CFG_DEFAULT_OV_TRIP_MV;
    cfg->ot_trip_deci_c  = CFG_DEFAULT_OT_TRIP_DECI_C;
    cfg->ot_hyst_deci_c  = CFG_DEFAULT_OT_HYST_DECI_C;
    cfg->comm_timeout_ms = CFG_DEFAULT_COMM_TIMEOUT_MS;
}

cfg_status_t config_validate(const charger_config_t *cfg)
{
    if (cfg->version != CONFIG_VERSION) {
        return CFG_ERR_VERSION;
    }

    const bool currents_ok =
        (cfg->max_current_a >= CURRENT_LIMIT_MIN_A) &&
        (cfg->max_current_a <= CURRENT_LIMIT_ABS_MAX_A) &&
        (cfg->current_limit_a >= CURRENT_LIMIT_MIN_A) &&
        (cfg->current_limit_a <= cfg->max_current_a) &&
        /* the trip point must sit above the highest current we allow */
        (cfg->oc_trip_ma >= (int32_t)cfg->max_current_a * 1000) &&
        (cfg->oc_trip_ma <= OC_TRIP_MAX_MA);

    const bool voltage_ok =
        (cfg->ov_trip_mv >= OV_TRIP_MIN_MV) && (cfg->ov_trip_mv <= OV_TRIP_MAX_MV);

    const bool temp_ok =
        (cfg->ot_trip_deci_c >= OT_TRIP_MIN_DECI_C) && (cfg->ot_trip_deci_c <= OT_TRIP_MAX_DECI_C) &&
        (cfg->ot_hyst_deci_c >= OT_HYST_MIN_DECI_C) && (cfg->ot_hyst_deci_c <= OT_HYST_MAX_DECI_C);

    const bool timeout_ok =
        (cfg->comm_timeout_ms >= COMM_TIMEOUT_MIN_MS) && (cfg->comm_timeout_ms <= COMM_TIMEOUT_MAX_MS);

    return (currents_ok && voltage_ok && temp_ok && timeout_ok) ? CFG_OK : CFG_ERR_RANGE;
}

/*
 * Bit-by-bit CRC-32 (same as zlib / Ethernet). A table-driven version would cost 1 KB
 * of Flash to speed up a 24-byte calculation that runs only on load and save.
 * Check value: crc32_ieee("123456789") == 0xCBF43926.
 */
uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;

    for (size_t i = 0u; i < len; i++) {
        crc ^= data[i];
        for (unsigned bit = 0u; bit < 8u; bit++) {
            if ((crc & 1u) != 0u) {
                crc = (crc >> 1) ^ CRC32_POLY_REFLECTED;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void config_serialize(const charger_config_t *cfg, uint8_t *out)
{
    put_u32(&out[0],  CONFIG_MAGIC);
    put_u16(&out[4],  cfg->version);
    out[6] = cfg->max_current_a;
    out[7] = cfg->current_limit_a;
    put_u32(&out[8],  (uint32_t)cfg->oc_trip_ma);
    put_u32(&out[12], (uint32_t)cfg->ov_trip_mv);
    put_u16(&out[16], (uint16_t)cfg->ot_trip_deci_c);
    put_u16(&out[18], (uint16_t)cfg->ot_hyst_deci_c);
    put_u32(&out[20], cfg->comm_timeout_ms);
    put_u32(&out[CONFIG_CRC_OFFSET], crc32_ieee(out, CONFIG_CRC_OFFSET));
}

static bool is_erased(const uint8_t *data, size_t len)
{
    for (size_t i = 0u; i < len; i++) {
        if (data[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

cfg_status_t config_deserialize(const uint8_t *in, charger_config_t *cfg)
{
    if (is_erased(in, CONFIG_RECORD_SIZE)) {
        return CFG_EMPTY;
    }
    if (get_u32(&in[0]) != CONFIG_MAGIC) {
        return CFG_ERR_MAGIC;
    }
    if (get_u32(&in[CONFIG_CRC_OFFSET]) != crc32_ieee(in, CONFIG_CRC_OFFSET)) {
        return CFG_ERR_CRC;
    }

    charger_config_t decoded;
    decoded.version         = get_u16(&in[4]);
    decoded.max_current_a   = in[6];
    decoded.current_limit_a = in[7];
    decoded.oc_trip_ma      = (int32_t)get_u32(&in[8]);
    decoded.ov_trip_mv      = (int32_t)get_u32(&in[12]);
    decoded.ot_trip_deci_c  = (int16_t)get_u16(&in[16]);
    decoded.ot_hyst_deci_c  = (int16_t)get_u16(&in[18]);
    decoded.comm_timeout_ms = get_u32(&in[20]);

    const cfg_status_t status = config_validate(&decoded);
    if (status == CFG_OK) {
        *cfg = decoded;
    }
    return status;
}

cfg_status_t config_load(const config_storage_t *storage, charger_config_t *cfg)
{
    uint8_t record[CONFIG_RECORD_SIZE];

    if (!storage->read(0u, record, CONFIG_RECORD_SIZE)) {
        return CFG_ERR_STORAGE;
    }
    return config_deserialize(record, cfg);
}

cfg_status_t config_save(const config_storage_t *storage, const charger_config_t *cfg)
{
    const cfg_status_t status = config_validate(cfg);
    if (status != CFG_OK) {
        return status;
    }

    uint8_t record[CONFIG_RECORD_SIZE];
    uint8_t stored[CONFIG_RECORD_SIZE];
    config_serialize(cfg, record);

    if (storage->read(0u, stored, CONFIG_RECORD_SIZE) &&
        (memcmp(record, stored, CONFIG_RECORD_SIZE) == 0)) {
        return CFG_UNCHANGED;
    }

    if (!storage->erase() || !storage->write(0u, record, CONFIG_RECORD_SIZE)) {
        return CFG_ERR_STORAGE;
    }
    if (!storage->read(0u, stored, CONFIG_RECORD_SIZE) ||
        (memcmp(record, stored, CONFIG_RECORD_SIZE) != 0)) {
        return CFG_ERR_STORAGE;
    }
    return CFG_OK;
}

const char *config_status_name(cfg_status_t status)
{
    switch (status) {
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
