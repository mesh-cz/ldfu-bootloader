// LDFU updater: discovery (section 6.1). Listens for beacons, alternates
// between the configured frequency, the default one and extra frequencies
// (4 s each), and keeps a table of the repeaters heard.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace scan
{
  struct Repeater
  {
    uint32_t id;
    uint16_t board;
    uint32_t bl_version;
    uint8_t  flags;        // bit0 token required, bit1 app valid, bit2 suspended session,
                           // bit3 accepts a bootloader update over the radio (LDFU 1.0.0rc.6+),
                           // bit4 and really copies it (LDFU 1.0.0rc.8+; rc.6/rc.7 copy 0 bytes)
    uint8_t  chunk;
    uint8_t  window;
    int8_t   rssi;         // beacon as heard by the updater
    int8_t   rssi_remote;  // last updater frame as heard by the repeater
    uint32_t freq;
    uint32_t susp_crc;
    uint32_t susp_size;
    uint16_t susp_next;
    uint32_t seen_ms;
    uint8_t  proto;        // protocol version of the beacon: 1 (LDFU 1.0.x) or 2 (1.1.0+)
    uint8_t  nonce[8];     // v2: the next START is proven with it (LDFU_NONCE_LEN)
  };

  void begin();
  void set_plan(uint32_t configured, const uint32_t *extra, size_t n_extra);
  void task();                          // call from loop() while no session runs
  void resume();                        // back to the scan plan after a session
  void handle_frame(const uint8_t *f, size_t len, int8_t rssi);   // a beacon heard anywhere
  const Repeater *find(uint32_t id);
  size_t          recent(const Repeater **out, size_t max);   // heard most recently first
  void list();
  void clear();
}
