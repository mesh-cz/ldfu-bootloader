/* LDFU simulator: no watchdog runs. */
#ifndef SIM_NRF_WDT_H
#define SIM_NRF_WDT_H

#include <stdbool.h>
#include <stdint.h>

static inline bool nrf_wdt_started(void *p) { (void) p; return false; }
static inline void nrf_wdt_reload_request_set(void *p, uint8_t i) { (void) p; (void) i; }

#endif
