/**
 * @file    flash_storage.h
 * @brief   Internal-Flash backend for the configuration record (FR-08.4, FR-08.5).
 *
 * STM32F103C8 (medium density): 64 KB Flash in 64 pages of 1 KB, erase granularity
 * one page, programming in 16-bit half-words, ~10 000 erase cycles per page
 * (datasheet). The linker script reserves the last page (0x0800FC00-0x0800FFFF) as
 * region CONFIG and shrinks the application FLASH region to 63 KB, so code can never
 * be placed there and this driver can never touch application code.
 *
 * Erase and program stall the CPU (the code runs from the same Flash). Page erase can
 * take up to ~40 ms (datasheet maximum), and interrupts are delayed for that time. The
 * application therefore only allows CONFIG_SAVE outside CHARGING, from the main loop.
 */
#ifndef FLASH_STORAGE_H
#define FLASH_STORAGE_H

#include "config_store.h"

/** Storage interface bound to the reserved CONFIG page. */
const config_storage_t *flash_storage_get(void);

#endif /* FLASH_STORAGE_H */
