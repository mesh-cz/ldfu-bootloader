/*
 * LDFU - MCU side of the SX1262 driver: SPI, GPIO, delays.
 *
 * Derived from the GDFU bootloader (src/radio/gdfu_radio_port.h),
 * Copyright (c) 2026 Joao Brazio, MIT License.
 */
#ifndef LDFU_RADIO_PORT_H
#define LDFU_RADIO_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int  ldfu_port_init(void);                    // pins, SPI, hardware reset pulse
void ldfu_port_deinit(void);                  // SPI off, its pins released (before the application)
void ldfu_port_delay_ms(uint32_t ms);
bool ldfu_port_dio1(void);                    // IRQ line level
void ldfu_port_front_end_rx(bool on);         // optional RXEN pin
int  ldfu_port_cmd_write(const uint8_t *cmd, size_t len);
// Writes wbuf, then reads rlen bytes (rbuf[0] is the SX1262 status byte).
int  ldfu_port_cmd_read(const uint8_t *wbuf, uint16_t wlen, uint8_t *rbuf, uint16_t rlen);
// len bytes from the hardware random number generator (nonce, session id).
void ldfu_port_random(uint8_t *out, size_t len);

#endif
