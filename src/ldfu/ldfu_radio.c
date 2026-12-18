/*
 * LDFU - SX1262 GFSK driver (bootloader side).
 *
 * Derived from the GDFU bootloader SX1262 HAL
 * (https://github.com/jbrazio/gdfu-bootloader, src/radio/gdfu_radio_hal.c),
 * Copyright (c) 2026 Joao Brazio, MIT License. See LICENSE for the full text.
 *
 * LDFU changes: run-time frequency with band check, image calibration values
 * per SX1262 datasheet table 9-2, per-board TCXO / DIO2 RF switch, DC-DC
 * regulator, LDFU modulation (50 kbps / 12.5 kHz / RX BW 117.3 kHz) and sync
 * word, receive-only polling API for the bootloader main loop.
 */
#include "ldfu_radio.h"
#include "ldfu_radio_port.h"
#include "ldfu_config.h"
#include "boards.h"

#include <string.h>

#define SX1262_SET_STANDBY              0x80
#define SX1262_SET_TX                   0x83
#define SX1262_SET_RX                   0x82
#define SX1262_SET_RF_FREQUENCY         0x86
#define SX1262_CALIBRATE                0x89
#define SX1262_CALIBRATE_IMAGE          0x98
#define SX1262_SET_REGULATOR_MODE       0x96
#define SX1262_SET_PACKET_TYPE          0x8A
#define SX1262_SET_TX_PARAMS            0x8E
#define SX1262_SET_MODULATION_PARAMS    0x8B
#define SX1262_SET_PACKET_PARAMS        0x8C
#define SX1262_SET_BUFFER_BASE_ADDRESS  0x8F
#define SX1262_SET_DIO_IRQ_PARAMS       0x08
#define SX1262_GET_IRQ_STATUS           0x12
#define SX1262_CLEAR_IRQ_STATUS         0x02
#define SX1262_SET_PA_CONFIG            0x95
#define SX1262_SET_DIO2_AS_RF_SWITCH    0x9D
#define SX1262_SET_DIO3_AS_TCXO         0x97
#define SX1262_WRITE_BUFFER             0x0E
#define SX1262_READ_BUFFER              0x1E
#define SX1262_WRITE_REGISTER           0x0D
#define SX1262_READ_REGISTER            0x1D
#define SX1262_GET_RX_BUFFER_STATUS     0x13
#define SX1262_GET_PACKET_STATUS        0x14

#define SX1262_IRQ_RX_DONE              0x0002
#define SX1262_IRQ_CRC_ERR              0x0040

// Board options (board.h). Every supported board so far uses a 1.8 V TCXO
// on DIO3 and DIO2 as the RF switch.
#ifndef SX1262_TCXO_VOLTAGE_CODE
#define SX1262_TCXO_VOLTAGE_CODE        0x02    // 1.8 V
#endif
#ifndef SX1262_DIO2_AS_RF_SWITCH
#define SX1262_DIO2_AS_RF_SWITCH        1
#endif

static uint8_t const s_standby[2]   = { SX1262_SET_STANDBY, 0x00 };
static uint8_t const s_clear_irq[3] = { SX1262_CLEAR_IRQ_STATUS, 0xFF, 0xFF };
static uint8_t s_rx_buf[LDFU_MAX_FRAME + 1];

bool ldfu_radio_freq_valid(uint32_t hz)
{
  return (hz >= 430000000u && hz <= 440000000u) ||
         (hz >= 863000000u && hz <= 870000000u) ||
         (hz >= 902000000u && hz <= 928000000u);
}

static int set_packet_params(uint8_t payload_len)
{
  uint8_t const pkt[10] = {
    SX1262_SET_PACKET_PARAMS,
    0x00, LDFU_PREAMBLE_BITS,  // preamble length (bits)
    0x05,                      // preamble detector 16 bits
    0x10,                      // sync word 16 bits
    0x00,                      // no address filtering
    0x01,                      // variable length
    payload_len,
    0x02,                      // CRC 2 bytes
    0x01,                      // whitening on
  };
  return ldfu_port_cmd_write(pkt, sizeof(pkt));
}

static void write_reg(uint16_t addr, uint8_t val)
{
  uint8_t const cmd[4] = { SX1262_WRITE_REGISTER, (uint8_t)(addr >> 8), (uint8_t) addr, val };
  ldfu_port_cmd_write(cmd, sizeof(cmd));
}

static uint8_t read_reg(uint16_t addr)
{
  uint8_t const cmd[3] = { SX1262_READ_REGISTER, (uint8_t)(addr >> 8), (uint8_t) addr };
  uint8_t rsp[2] = { 0 };
  ldfu_port_cmd_read(cmd, sizeof(cmd), rsp, sizeof(rsp));
  return rsp[1];
}

int ldfu_radio_init(uint32_t freq_hz, int8_t tx_power_dbm)
{
  if (!ldfu_radio_freq_valid(freq_hz)) return -1;
  if (ldfu_port_init() != 0) return -1;
  if (ldfu_port_cmd_write(s_standby, sizeof(s_standby)) != 0) return -1;

  uint8_t const reg[2] = { SX1262_SET_REGULATOR_MODE, 0x01 };  // DC-DC
  ldfu_port_cmd_write(reg, sizeof(reg));

#if SX1262_TCXO_VOLTAGE_CODE != 0xFF
  uint8_t const tcxo[5] = { SX1262_SET_DIO3_AS_TCXO, SX1262_TCXO_VOLTAGE_CODE, 0x00, 0x01, 0x40 }; // 5 ms
  ldfu_port_cmd_write(tcxo, sizeof(tcxo));
#endif
#if SX1262_DIO2_AS_RF_SWITCH
  uint8_t const rfsw[2] = { SX1262_SET_DIO2_AS_RF_SWITCH, 0x01 };
  ldfu_port_cmd_write(rfsw, sizeof(rfsw));
#endif

  uint8_t const cal[2] = { SX1262_CALIBRATE, 0x7F };
  ldfu_port_cmd_write(cal, sizeof(cal));
  ldfu_port_delay_ms(5);

  // Image calibration, SX1262 datasheet table 9-2.
  uint8_t cimg[3] = { SX1262_CALIBRATE_IMAGE, 0x6B, 0x6F };            // 430-440 MHz
  if (freq_hz > 900000000u)      { cimg[1] = 0xE1; cimg[2] = 0xE9; }   // 902-928 MHz
  else if (freq_hz > 800000000u) { cimg[1] = 0xD7; cimg[2] = 0xDB; }   // 863-870 MHz
  ldfu_port_cmd_write(cimg, sizeof(cimg));
  ldfu_port_delay_ms(5);

  uint8_t const pkt_type[2] = { SX1262_SET_PACKET_TYPE, 0x00 };        // GFSK
  if (ldfu_port_cmd_write(pkt_type, sizeof(pkt_type)) != 0) return -1;

  uint32_t const rf = (uint32_t)(((uint64_t) freq_hz << 25) / 32000000u);
  uint8_t const fcmd[5] = { SX1262_SET_RF_FREQUENCY, (uint8_t)(rf >> 24), (uint8_t)(rf >> 16), (uint8_t)(rf >> 8), (uint8_t) rf };
  if (ldfu_port_cmd_write(fcmd, sizeof(fcmd)) != 0) return -1;

  uint8_t const pa[5] = { SX1262_SET_PA_CONFIG, 0x04, 0x07, 0x00, 0x01 };  // SX1262 high-power PA
  ldfu_port_cmd_write(pa, sizeof(pa));
  uint8_t const txp[3] = { SX1262_SET_TX_PARAMS, (uint8_t) tx_power_dbm, 0x04 };
  ldfu_port_cmd_write(txp, sizeof(txp));

  uint32_t const br   = (32u * 32000000u) / LDFU_BITRATE_BPS;
  uint32_t const fdev = (uint32_t)(((uint64_t) LDFU_DEVIATION_HZ << 25) / 32000000u);
  uint8_t const mod[9] = {
    SX1262_SET_MODULATION_PARAMS,
    (uint8_t)(br >> 16), (uint8_t)(br >> 8), (uint8_t) br,
    0x09,                 // Gaussian BT 0.5
    LDFU_RX_BW_REG,
    (uint8_t)(fdev >> 16), (uint8_t)(fdev >> 8), (uint8_t) fdev,
  };
  if (ldfu_port_cmd_write(mod, sizeof(mod)) != 0) return -1;
  if (set_packet_params(0xFF) != 0) return -1;

  write_reg(0x06C0, LDFU_SYNC_WORD_0);
  write_reg(0x06C1, LDFU_SYNC_WORD_1);
  write_reg(0x0889, read_reg(0x0889) | 0x04);   // GFSK TX modulation errata
  write_reg(0x08AC, 0x96);                       // RX boosted gain

  uint8_t const base[3] = { SX1262_SET_BUFFER_BASE_ADDRESS, 0x00, 0x00 };
  ldfu_port_cmd_write(base, sizeof(base));

  // DIO1: TX_DONE | RX_DONE | CRC_ERR | TIMEOUT
  uint8_t const irq[9] = { SX1262_SET_DIO_IRQ_PARAMS, 0x02, 0x43, 0x02, 0x43, 0x00, 0x00, 0x00, 0x00 };
  return ldfu_port_cmd_write(irq, sizeof(irq));
}

int ldfu_radio_send(const uint8_t *data, size_t len, uint32_t timeout_ms)
{
  if (len == 0 || len > LDFU_MAX_FRAME) return -1;

  ldfu_port_cmd_write(s_standby, sizeof(s_standby));
  set_packet_params((uint8_t) len);
  ldfu_port_cmd_write(s_clear_irq, sizeof(s_clear_irq));

  uint8_t tx[LDFU_MAX_FRAME + 2];
  tx[0] = SX1262_WRITE_BUFFER;
  tx[1] = 0x00;
  memcpy(&tx[2], data, len);
  if (ldfu_port_cmd_write(tx, len + 2) != 0) return -1;

  ldfu_port_front_end_rx(false);
  uint8_t const go[4] = { SX1262_SET_TX, 0x00, 0x00, 0x00 };
  if (ldfu_port_cmd_write(go, sizeof(go)) != 0) return -1;

  while (timeout_ms--)
  {
    if (ldfu_port_dio1())
    {
      ldfu_port_cmd_write(s_clear_irq, sizeof(s_clear_irq));
      ldfu_port_cmd_write(s_standby, sizeof(s_standby));
      return 0;
    }
    ldfu_port_delay_ms(1);
  }
  ldfu_port_cmd_write(s_standby, sizeof(s_standby));
  return -1;
}

int ldfu_radio_rx_start(void)
{
  ldfu_port_cmd_write(s_standby, sizeof(s_standby));
  set_packet_params(0xFF);
  ldfu_port_cmd_write(s_clear_irq, sizeof(s_clear_irq));
  ldfu_port_front_end_rx(true);
  uint8_t const rx[4] = { SX1262_SET_RX, 0xFF, 0xFF, 0xFF };   // continuous
  return ldfu_port_cmd_write(rx, sizeof(rx)) == 0 ? LDFU_RADIO_DONE : LDFU_RADIO_ERROR;
}

int ldfu_radio_rx_poll(uint8_t *buf, size_t cap, size_t *len, int8_t *rssi)
{
  if (!ldfu_port_dio1()) return LDFU_RADIO_PENDING;

  uint8_t const icmd[1] = { SX1262_GET_IRQ_STATUS };
  uint8_t irsp[3] = { 0 };
  if (ldfu_port_cmd_read(icmd, sizeof(icmd), irsp, sizeof(irsp)) != 0) return LDFU_RADIO_ERROR;
  uint16_t const irq = (uint16_t)((irsp[1] << 8) | irsp[2]);
  ldfu_port_cmd_write(s_clear_irq, sizeof(s_clear_irq));

  if ((irq & SX1262_IRQ_CRC_ERR) || !(irq & SX1262_IRQ_RX_DONE))
  {
    return ldfu_radio_rx_start() == LDFU_RADIO_DONE ? LDFU_RADIO_PENDING : LDFU_RADIO_ERROR;
  }

  uint8_t const scmd[1] = { SX1262_GET_RX_BUFFER_STATUS };
  uint8_t srsp[3] = { 0 };
  if (ldfu_port_cmd_read(scmd, sizeof(scmd), srsp, sizeof(srsp)) != 0) return LDFU_RADIO_ERROR;
  uint8_t const plen = srsp[1];
  if (plen == 0 || (size_t) plen > cap) return ldfu_radio_rx_start() == LDFU_RADIO_DONE ? LDFU_RADIO_PENDING : LDFU_RADIO_ERROR;

  uint8_t const rcmd[2] = { SX1262_READ_BUFFER, srsp[2] };
  if (ldfu_port_cmd_read(rcmd, sizeof(rcmd), s_rx_buf, (uint16_t)(plen + 1)) != 0) return LDFU_RADIO_ERROR;
  memcpy(buf, &s_rx_buf[1], plen);
  *len = plen;

  if (rssi)
  {
    uint8_t const pcmd[1] = { SX1262_GET_PACKET_STATUS };
    uint8_t prsp[4] = { 0 };
    *rssi = ldfu_port_cmd_read(pcmd, sizeof(pcmd), prsp, sizeof(prsp)) == 0 ? (int8_t)(-(int) prsp[2] / 2) : 0;
  }
  // The radio stays in continuous RX: the DATA frames of a window arrive back
  // to back and most of them get no answer.
  return LDFU_RADIO_DONE;
}

void ldfu_radio_sleep(void)
{
  ldfu_port_front_end_rx(false);
  ldfu_port_cmd_write(s_standby, sizeof(s_standby));
}
