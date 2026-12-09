/**
 * @file    diagnostics.h
 * @brief   HELP, STATUS and FAULTS reports (FR-09). Portable C99.
 *
 * Every report ends with a line starting with "OK", so a test tool can tell where
 * the response ends.
 */
#ifndef DIAGNOSTICS_H
#define DIAGNOSTICS_H

#include <stdint.h>

struct charger_app;

void diag_print_help(const struct charger_app *app);
void diag_print_status(const struct charger_app *app, uint32_t now_ms);
void diag_print_faults(const struct charger_app *app);

#endif /* DIAGNOSTICS_H */
