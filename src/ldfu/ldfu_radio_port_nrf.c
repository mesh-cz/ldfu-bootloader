/*
 * LDFU - nRF52840 port of the SX1262 driver: bare SPIM2 with polling, GPIO.
 * MIT License, see LICENSE.
 *
 * Interface derived from the GDFU bootloader (src/radio/gdfu_radio_port.h),
 * Copyright (c) 2026 Joao Brazio, MIT License. This implementation drives the
 * SPIM registers directly (no nrfx driver, no interrupt) to keep the
 * bootloader small.
 *
 * Board pins (board.h): SX1262_CS_PIN, SX1262_RESET_PIN, SX1262_BUSY_PIN,
 * SX1262_DIO1_PIN, SX1262_SCK_PIN, SX1262_MOSI_PIN, SX1262_MISO_PIN.
 * Optional: SX1262_POWER_EN_PIN (high before reset), SX1262_RXEN_PIN
 * (high for RX, low for TX), SX1262_EN_PIN (held high, e.g. E22P RXEN tied
 * like the MeshCore firmware does).
 */
#include "ldfu_radio_port.h"
#include "ldfu_config.h"
#include "boards.h"

#include <string.h>
#include "nrfx.h"
#include "nrf_gpio.h"
#include "nrf_spim.h"

#define LDFU_SPIM  NRF_SPIM2   // SPIM0 drives the display on some boards; SPIM3 has errata

static uint8_t s_tx[LDFU_MAX_FRAME + 4];
static uint8_t s_rx[LDFU_MAX_FRAME + 4];
static bool    s_inited = false;

static int wait_busy(void)
{
  for (uint32_t us = 20000; nrf_gpio_pin_read(SX1262_BUSY_PIN); us--)
  {
    if (us == 0) return -1;
    NRFX_DELAY_US(1);
  }
  return 0;
}

// One SPI transaction: wlen bytes out, then rlen bytes in (NOP 0x00 clocked out).
static int xfer(const uint8_t *w, size_t wlen, uint8_t *r, size_t rlen)
{
  size_t const total = wlen + rlen;
  if (total > sizeof(s_tx) || wait_busy() != 0) return -1;

  memcpy(s_tx, w, wlen);   // EasyDMA reads RAM only; commands may live in flash
  nrf_gpio_pin_clear(SX1262_CS_PIN);
  nrf_spim_tx_buffer_set(LDFU_SPIM, s_tx, wlen);
  nrf_spim_rx_buffer_set(LDFU_SPIM, r ? s_rx : NULL, r ? total : 0);
  nrf_spim_event_clear(LDFU_SPIM, NRF_SPIM_EVENT_END);
  nrf_spim_task_trigger(LDFU_SPIM, NRF_SPIM_TASK_START);

  uint32_t us = 10000;
  while (!nrf_spim_event_check(LDFU_SPIM, NRF_SPIM_EVENT_END))
  {
    if (us-- == 0) { nrf_gpio_pin_set(SX1262_CS_PIN); return -1; }
    NRFX_DELAY_US(1);
  }
  nrf_gpio_pin_set(SX1262_CS_PIN);

  if (r) memcpy(r, &s_rx[wlen], rlen);
  return 0;
}

int ldfu_port_cmd_write(const uint8_t *cmd, size_t len)
{
  return xfer(cmd, len, NULL, 0);
}

int ldfu_port_cmd_read(const uint8_t *wbuf, uint16_t wlen, uint8_t *rbuf, uint16_t rlen)
{
  return xfer(wbuf, wlen, rbuf, rlen);
}

void ldfu_port_front_end_rx(bool on)
{
#ifdef SX1262_RXEN_PIN
  nrf_gpio_pin_write(SX1262_RXEN_PIN, on);
#else
  (void) on;
#endif
}

int ldfu_port_init(void)
{
  if (!s_inited)
  {
#ifdef SX1262_POWER_EN_PIN
    nrf_gpio_cfg_output(SX1262_POWER_EN_PIN);
    nrf_gpio_pin_set(SX1262_POWER_EN_PIN);
    NRFX_DELAY_MS(10);
#endif
#ifdef SX1262_EN_PIN
    nrf_gpio_cfg_output(SX1262_EN_PIN);
    nrf_gpio_pin_set(SX1262_EN_PIN);
#endif
#ifdef SX1262_RXEN_PIN
    nrf_gpio_cfg_output(SX1262_RXEN_PIN);
    nrf_gpio_pin_clear(SX1262_RXEN_PIN);
#endif
    nrf_gpio_cfg_output(SX1262_CS_PIN);
    nrf_gpio_pin_set(SX1262_CS_PIN);
    nrf_gpio_cfg_output(SX1262_RESET_PIN);
    nrf_gpio_pin_set(SX1262_RESET_PIN);
    nrf_gpio_cfg_input(SX1262_BUSY_PIN, NRF_GPIO_PIN_NOPULL);
    nrf_gpio_cfg_input(SX1262_DIO1_PIN, NRF_GPIO_PIN_NOPULL);
    nrf_gpio_cfg_output(SX1262_SCK_PIN);
    nrf_gpio_cfg_output(SX1262_MOSI_PIN);
    nrf_gpio_cfg_input(SX1262_MISO_PIN, NRF_GPIO_PIN_NOPULL);

    nrf_spim_pins_set(LDFU_SPIM, SX1262_SCK_PIN, SX1262_MOSI_PIN, SX1262_MISO_PIN);
    nrf_spim_frequency_set(LDFU_SPIM, NRF_SPIM_FREQ_8M);
    nrf_spim_configure(LDFU_SPIM, NRF_SPIM_MODE_0, NRF_SPIM_BIT_ORDER_MSB_FIRST);
    nrf_spim_orc_set(LDFU_SPIM, 0x00);
    nrf_spim_enable(LDFU_SPIM);
    s_inited = true;
  }

  nrf_gpio_pin_clear(SX1262_RESET_PIN);
  NRFX_DELAY_MS(2);
  nrf_gpio_pin_set(SX1262_RESET_PIN);
  NRFX_DELAY_MS(15);
  return 0;
}

// The application drives the radio with its own SPI (Arduino core: SPIM3) on
// the same pins. A SPIM2 left enabled keeps them, and the application's radio
// start fails (MeshCore then halts).
void ldfu_port_deinit(void)
{
  nrf_spim_disable(LDFU_SPIM);
  nrf_spim_pins_set(LDFU_SPIM, NRF_SPIM_PIN_NOT_CONNECTED, NRF_SPIM_PIN_NOT_CONNECTED,
                    NRF_SPIM_PIN_NOT_CONNECTED);
  s_inited = false;
}

void ldfu_port_delay_ms(uint32_t ms)
{
  NRFX_DELAY_MS(ms);
}

bool ldfu_port_dio1(void)
{
  return nrf_gpio_pin_read(SX1262_DIO1_PIN) != 0;
}

// RNG peripheral with bias correction (about 120 us a byte). Radio DFU runs
// without the SoftDevice, so the peripheral is free.
void ldfu_port_random(uint8_t *out, size_t len)
{
  NRF_RNG->CONFIG = RNG_CONFIG_DERCEN_Msk;
  NRF_RNG->EVENTS_VALRDY = 0;
  NRF_RNG->TASKS_START = 1;
  while (len--)
  {
    while (!NRF_RNG->EVENTS_VALRDY) { }
    NRF_RNG->EVENTS_VALRDY = 0;
    *out++ = (uint8_t) NRF_RNG->VALUE;
  }
  NRF_RNG->TASKS_STOP = 1;
}
