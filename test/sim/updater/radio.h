// LDFU updater: SX1262 in GFSK mode with the LDFU link parameters, and the
// RF front end of the Heltec V4 (GC1109 or KCT8103L; other boards have none).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace radio
{
  bool        init(uint32_t freq_hz, int8_t power_dbm, bool lna);
  bool        set_freq(uint32_t freq_hz);
  uint32_t    freq();
  bool        set_power(int8_t power_dbm);
  void        set_lna(bool on);

  // Blocking transmit, then back to continuous RX.
  bool        send(const uint8_t *buf, size_t len);

  // Received frame length (CRC ok), 0 if none.
  int         poll(uint8_t *buf, size_t cap, int8_t *rssi);

  // Instantaneous RSSI (channel busy check).
  float       rssi_now();

  const char *fem_name();   // "GC1109", "KCT8103L" or "none"

  // Before deep sleep: SX1262 in sleep, front end and LED off, the pins held
  // in that state through the sleep (a reset releases them).
  void        shutdown();
}
