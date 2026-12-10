/*
 * config_store.h - charger configuration: defaults, validation and storage.
 *
 * The record is written field by field into a fixed little-endian layout instead of
 * dumping the struct, so the stored format does not depend on compiler padding or
 * on the struct ever being reordered:
 *
 *   offset size field
 *        0    4 magic            CONFIG_MAGIC, "EVC1"
 *        4    2 version          CONFIG_VERSION
 *        6    1 max_current_a
 *        7    1 current_limit_a
 *        8    4 oc_trip_ma       int32
 *       12    4 ov_trip_mv       int32
 *       16    2 ot_trip_deci_c   int16
 *       18    2 ot_hyst_deci_c   int16
 *       20    4 comm_timeout_ms
 *       24    4 crc32            CRC-32 (IEEE 802.3) of bytes 0..23
 *
 * Storage goes through config_storage_t, so the unit tests use a RAM array and the
 * target uses the reserved Flash page.
 */
#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONFIG_MAGIC        0x31435645u     /* 'E','V','C','1' read as little-endian */
#define CONFIG_VERSION      1u
#define CONFIG_RECORD_SIZE  28u
#define CONFIG_CRC_OFFSET   24u

typedef struct {
    uint16_t version;
    uint8_t  max_current_a;
    uint8_t  current_limit_a;
    int32_t  oc_trip_ma;
    int32_t  ov_trip_mv;
    int16_t  ot_trip_deci_c;
    int16_t  ot_hyst_deci_c;
    uint32_t comm_timeout_ms;
} charger_config_t;

typedef enum {
    CFG_OK = 0,
    CFG_UNCHANGED,      /* save skipped, the same record is already stored */
    CFG_EMPTY,          /* storage erased, nothing saved yet */
    CFG_ERR_MAGIC,
    CFG_ERR_CRC,
    CFG_ERR_VERSION,
    CFG_ERR_RANGE,
    CFG_ERR_STORAGE     /* read/erase/write failed, or read-back did not match */
} cfg_status_t;

/* Offsets are from the start of the storage area. write() gets even offsets and
 * lengths, because the STM32F1 programs Flash in 16-bit half-words. */
typedef struct {
    bool (*read)(uint32_t offset, uint8_t *dst, uint32_t len);
    bool (*erase)(void);
    bool (*write)(uint32_t offset, const uint8_t *src, uint32_t len);
} config_storage_t;

void         config_set_defaults(charger_config_t *cfg);
cfg_status_t config_validate(const charger_config_t *cfg);

uint32_t     crc32_ieee(const uint8_t *data, size_t len);

/* out must have room for CONFIG_RECORD_SIZE bytes. */
void         config_serialize(const charger_config_t *cfg, uint8_t *out);

/* Checks in order: erased, magic, CRC, version, ranges. cfg is only written on CFG_OK. */
cfg_status_t config_deserialize(const uint8_t *in, charger_config_t *cfg);

/* cfg is only written on CFG_OK. */
cfg_status_t config_load(const config_storage_t *storage, charger_config_t *cfg);

/*
 * Rejects an invalid cfg. Skips the erase when the stored record is already identical
 * (saves Flash wear), and reads the record back after writing to verify it.
 */
cfg_status_t config_save(const config_storage_t *storage, const charger_config_t *cfg);

const char  *config_status_name(cfg_status_t status);

#endif /* CONFIG_STORE_H */
