/**
 * @file    config_store.h
 * @brief   Configuration record: defaults, validation, CRC-32 and persistence (FR-08).
 *
 * The record is serialised field by field into a fixed little-endian byte layout, so the
 * stored format does not depend on compiler struct padding:
 *
 *   offset size field
 *        0    4 magic            CONFIG_MAGIC ("EVC1")
 *        4    2 version          CONFIG_VERSION
 *        6    1 max_current_a
 *        7    1 current_limit_a
 *        8    4 oc_trip_ma       (int32)
 *       12    4 ov_trip_mv       (int32)
 *       16    2 ot_trip_dc       (int16)
 *       18    2 ot_hyst_dc       (int16)
 *       20    4 comm_timeout_ms
 *       24    4 crc32            CRC-32/IEEE (reflected, poly 0xEDB88320) of bytes 0..23
 *
 * Storage is reached through config_storage_t, so host tests use a RAM backend and the
 * target uses internal Flash. Portable C99.
 */
#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONFIG_MAGIC        0x31435645u  /* bytes 'E','V','C','1' in little-endian order */
#define CONFIG_VERSION      1u
#define CONFIG_RECORD_SIZE  28u
#define CONFIG_CRC_OFFSET   24u

typedef struct {
    uint16_t version;
    uint8_t  max_current_a;
    uint8_t  current_limit_a;
    int32_t  oc_trip_ma;
    int32_t  ov_trip_mv;
    int16_t  ot_trip_dc;
    int16_t  ot_hyst_dc;
    uint32_t comm_timeout_ms;
} charger_config_t;

typedef enum {
    CFG_OK = 0,
    CFG_UNCHANGED,      /**< save skipped: identical record already stored (no erase) */
    CFG_EMPTY,          /**< storage erased (all 0xFF): no record saved yet           */
    CFG_ERR_MAGIC,
    CFG_ERR_CRC,
    CFG_ERR_VERSION,
    CFG_ERR_RANGE,
    CFG_ERR_STORAGE     /**< backend read/erase/write failed or verify mismatch       */
} cfg_status_t;

/**
 * Storage backend. Offsets are relative to the start of the reserved region.
 * write() is called with even offsets and lengths (STM32F1 programs half-words).
 */
typedef struct {
    bool (*read)(uint32_t offset, uint8_t *dst, uint32_t len);
    bool (*erase)(void);
    bool (*write)(uint32_t offset, const uint8_t *src, uint32_t len);
} config_storage_t;

void         config_set_defaults(charger_config_t *cfg);
/** Range checks from docs/requirements.md section 1.2 (version included). */
cfg_status_t config_validate(const charger_config_t *cfg);

uint32_t     crc32_ieee(const uint8_t *data, size_t len);

/** Serialise and append the CRC. @p out must hold CONFIG_RECORD_SIZE bytes. */
void         config_serialize(const charger_config_t *cfg, uint8_t *out);
/**
 * Check and decode a record: empty -> magic -> CRC -> version -> ranges.
 * @p cfg is written only when the result is CFG_OK.
 */
cfg_status_t config_deserialize(const uint8_t *in, charger_config_t *cfg);

/** Read and decode the stored record. @p cfg is written only on CFG_OK. */
cfg_status_t config_load(const config_storage_t *st, charger_config_t *cfg);
/**
 * Validate, then store @p cfg. Skips erase/write when the stored record is identical
 * (CFG_UNCHANGED) to save Flash endurance. Reads back and compares after writing.
 */
cfg_status_t config_save(const config_storage_t *st, const charger_config_t *cfg);

const char  *config_status_name(cfg_status_t s);

#endif /* CONFIG_STORE_H */
