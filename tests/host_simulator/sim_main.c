/*
 * sim_main.c - host simulator: the real application core (charger_app, all App modules
 * and the simulated sensors) driven over stdin/stdout with virtual time.
 *
 * Usage:  host_sim [--flash FILE] [--start-ms N]
 *
 * Every stdin line is a firmware command, exactly as it would arrive over UART, except
 * lines starting with '#', which are simulator meta-commands:
 *   #TICK n         advance virtual time by n ms, running the superloop every 1 ms
 *   #STALL n        advance time by n ms WITHOUT running the loop (simulates a hang)
 *   #SENSOR_FAIL b  1 = sensor reads fail (fault 0x07), 0 = normal
 *   #CONTACTOR      report the physical output level as seen by the "hardware"
 *   #QUIT           exit
 * Each meta-command answers with one line starting with "#OK" or "#ERR".
 *
 * --flash FILE emulates the reserved 1 KB Flash page in a file, so configuration
 * persistence can be tested across simulator restarts.
 *
 * Timing values (exec/fault response in us) are not available on the host and read 0;
 * they are measured on the target with the DWT cycle counter.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "charger_app.h"
#include "sensor_backend.h"

#define FLASH_PAGE_SIZE 1024u

static bool     g_contactor;
static uint32_t g_contactor_switches;
static uint8_t  g_flash[FLASH_PAGE_SIZE];
static const char *g_flash_file;

static void hw_write(const char *s)
{
    fputs(s, stdout);
}

static void hw_set_contactor(bool on)
{
    if (on != g_contactor) {
        g_contactor_switches++;
    }
    g_contactor = on;
}

static void hw_set_fault_led(bool on)
{
    (void)on;
}

/* No cycle counter on the host: timing values in STATUS read 0. */
static uint32_t hw_cycle_count(void)
{
    return 0u;
}

static void flash_persist(void)
{
    if (g_flash_file != NULL) {
        FILE *f = fopen(g_flash_file, "wb");
        if (f != NULL) {
            (void)fwrite(g_flash, 1, sizeof g_flash, f);
            fclose(f);
        }
    }
}

static bool flash_read(uint32_t off, uint8_t *dst, uint32_t len)
{
    if ((off > FLASH_PAGE_SIZE) || (len > FLASH_PAGE_SIZE - off)) {
        return false;
    }
    memcpy(dst, &g_flash[off], len);
    return true;
}

static bool flash_erase(void)
{
    memset(g_flash, 0xFF, sizeof g_flash);
    flash_persist();
    return true;
}

static bool flash_write(uint32_t off, const uint8_t *src, uint32_t len)
{
    if ((off > FLASH_PAGE_SIZE) || (len > FLASH_PAGE_SIZE - off) || (off % 2u) || (len % 2u)) {
        return false;
    }
    for (uint32_t i = 0; i < len; i++) {
        if (g_flash[off + i] != 0xFFu) {
            return false; /* like real Flash: can only program erased cells */
        }
    }
    memcpy(&g_flash[off], src, len);
    flash_persist();
    return true;
}

static const config_storage_t g_storage = { flash_read, flash_erase, flash_write };

int main(int argc, char **argv)
{
    uint32_t now = 0u;

#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); /* keep the firmware's "\r\n" unchanged */
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    setvbuf(stdout, NULL, _IONBF, 0);

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--flash") == 0) && (i + 1 < argc)) {
            g_flash_file = argv[++i];
        } else if ((strcmp(argv[i], "--start-ms") == 0) && (i + 1 < argc)) {
            now = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else {
            fprintf(stderr, "usage: %s [--flash FILE] [--start-ms N]\n", argv[0]);
            return 2;
        }
    }

    memset(g_flash, 0xFF, sizeof g_flash);
    if (g_flash_file != NULL) {
        FILE *f = fopen(g_flash_file, "rb");
        if (f != NULL) {
            (void)fread(g_flash, 1, sizeof g_flash, f);
            fclose(f);
        }
    }

    sensor_sim_init();
    static const charger_port_t port = {
        .write         = hw_write,
        .set_contactor = hw_set_contactor,
        .set_fault_led = hw_set_fault_led,
        .read_sensors  = sensor_sim_read,
        .inject        = sensor_sim_inject,
        .cycle_count   = hw_cycle_count,
        .cycles_per_us = 0u,
        .storage       = &g_storage,
    };
    static charger_app_t app;
    g_contactor = true; /* deliberately wrong: init must force it OFF */
    if (!charger_app_init(&app, &port, now)) {
        fprintf(stderr, "charger_app_init failed\n");
        return 1;
    }

    char line[4096];
    while (fgets(line, sizeof line, stdin) != NULL) {
        size_t n = strlen(line);
        const bool complete = (n > 0u) && (line[n - 1u] == '\n');

        if (line[0] == '#') {
            unsigned long arg = 0ul;
            if (sscanf(line, "#TICK %lu", &arg) == 1) {
                for (unsigned long k = 0; k < arg; k++) {
                    now++;
                    charger_app_poll(&app, now);
                }
                printf("#OK now=%lu contactor=%s\n", (unsigned long)now, g_contactor ? "ON" : "OFF");
            } else if (sscanf(line, "#STALL %lu", &arg) == 1) {
                now += (uint32_t)arg;
                printf("#OK now=%lu\n", (unsigned long)now);
            } else if (sscanf(line, "#SENSOR_FAIL %lu", &arg) == 1) {
                sensor_sim_set_failed(arg != 0ul);
                printf("#OK sensor_fail=%lu\n", arg);
            } else if (strncmp(line, "#CONTACTOR", 10) == 0) {
                printf("#OK contactor=%s switches=%lu\n", g_contactor ? "ON" : "OFF",
                       (unsigned long)g_contactor_switches);
            } else if (strncmp(line, "#QUIT", 5) == 0) {
                break;
            } else {
                printf("#ERR unknown_meta\n");
            }
            continue;
        }

        /* Firmware input: deliver byte by byte, exactly like the UART RX path. */
        for (size_t i = 0; i < n; i++) {
            if ((line[i] != '\n') && (line[i] != '\r')) {
                charger_app_rx_char(&app, line[i], now);
            }
        }
        if (complete) {
            charger_app_rx_char(&app, '\r', now);
        }
    }
    return 0;
}
