/*
 * LDFU - SX1262 GFSK driver (bootloader side).
 *
 * Derived from the GDFU bootloader SX1262 HAL
 * (https://github.com/jbrazio/gdfu-bootloader, src/radio/gdfu_radio_hal.*),
 * Copyright (c) 2026 Joao Brazio, MIT License. Changed for LDFU: frequency
 * chosen at run time, per-board TCXO / RF switch / front-end pins, LDFU
 * modulation and sync word.
 */
#ifndef LDFU_RADIO_H
#define LDFU_RADIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LDFU_RADIO_DONE      0
#define LDFU_RADIO_PENDING   1
#define LDFU_RADIO_ERROR   (-1)

bool ldfu_radio_freq_valid(uint32_t freq_hz);

// Resets and configures the chip for LDFU GFSK on freq_hz.
int  ldfu_radio_init(uint32_t freq_hz, int8_t tx_power_dbm);

// Blocking send (a 255-byte frame takes ~45 ms at 50 kbps).
int  ldfu_radio_send(const uint8_t *buf, size_t len, uint32_t timeout_ms);

// Non-blocking receive: start continuous RX, then poll from the main loop.
int  ldfu_radio_rx_start(void);
int  ldfu_radio_rx_poll(uint8_t *buf, size_t cap, size_t *len, int8_t *rssi);

void ldfu_radio_sleep(void);

#endif
