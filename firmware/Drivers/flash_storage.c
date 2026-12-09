/**
 * @file    flash_storage.c
 * @brief   Internal-Flash backend for the configuration record.
 */
#include "flash_storage.h"

#include <string.h>

#include "stm32f1xx_hal.h"

/* Provided by the linker script (STM32F103C8Tx_FLASH.ld). */
extern const uint8_t _config_start[];
extern const uint8_t _config_end[];

static uint32_t region_addr(void) { return (uint32_t)_config_start; }
static uint32_t region_size(void) { return (uint32_t)(_config_end - _config_start); }

static bool in_region(uint32_t offset, uint32_t len)
{
    const uint32_t size = region_size();
    return (offset <= size) && (len <= size - offset);
}

static bool flash_read(uint32_t offset, uint8_t *dst, uint32_t len)
{
    if ((dst == NULL) || !in_region(offset, len)) {
        return false;
    }
    memcpy(dst, &_config_start[offset], len);  /* Flash is memory-mapped */
    return true;
}

static bool flash_erase(void)
{
    /* The region must be exactly one aligned page, or we could erase code. */
    if ((region_size() != FLASH_PAGE_SIZE) || ((region_addr() % FLASH_PAGE_SIZE) != 0u)) {
        return false;
    }
    FLASH_EraseInitTypeDef e = {0};
    e.TypeErase   = FLASH_TYPEERASE_PAGES;
    e.Banks       = FLASH_BANK_1;
    e.PageAddress = region_addr();
    e.NbPages     = 1u;
    uint32_t page_error = 0u;

    bool ok = (HAL_FLASH_Unlock() == HAL_OK);
    ok = ok && (HAL_FLASHEx_Erase(&e, &page_error) == HAL_OK);
    (void)HAL_FLASH_Lock();
    return ok && (page_error == 0xFFFFFFFFu);  /* HAL: 0xFFFFFFFF means no error */
}

static bool flash_write(uint32_t offset, const uint8_t *src, uint32_t len)
{
    if ((src == NULL) || !in_region(offset, len) || ((offset % 2u) != 0u) || ((len % 2u) != 0u)) {
        return false;
    }
    bool ok = (HAL_FLASH_Unlock() == HAL_OK);
    for (uint32_t i = 0u; ok && (i < len); i += 2u) {
        const uint16_t hw = (uint16_t)(src[i] | ((uint16_t)src[i + 1u] << 8)); /* little-endian */
        ok = (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, region_addr() + offset + i, hw) == HAL_OK);
    }
    (void)HAL_FLASH_Lock();
    return ok;
}

static const config_storage_t s_storage = { flash_read, flash_erase, flash_write };

const config_storage_t *flash_storage_get(void)
{
    return &s_storage;
}
