// LDFU simulator: the updater side around the real session code
// (updater/session.cpp): firmware store, scan table, history, events.
// MIT License, see LICENSE.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace upd
{
  struct Firmware
  {
    std::vector<uint8_t> bin;
    std::vector<uint8_t> dat;
    bool        bootloader = false;
    std::string name;
    uint32_t    crc_override = 0;   // != 0: claim this CRC32 instead of the real one
  };

  struct Result
  {
    bool        ran = false;     // a session ran (the repeater was heard)
    bool        ok = false;
    std::string msg;
    uint32_t    secs = 0;
  };

  struct Beacon
  {
    bool     heard = false;
    uint32_t id = 0;
    uint16_t board = 0;
    uint8_t  flags = 0;
    uint32_t susp_crc = 0, susp_size = 0;
    uint16_t susp_next = 0;
  };

  void reset();
  int  add_firmware(const Firmware &fw);              // slot
  // Listens on the current frequency until a beacon of any repeater arrives.
  Beacon wait_beacon(uint32_t timeout_ms);
  // One session as the updater runs it: resume when the beacon offers it.
  // cancel_after_ms: the user cancels after that many ms (0: never).
  Result run(int slot, const uint8_t token[8], uint32_t timeout_beacon_ms = 15000, uint32_t cancel_after_ms = 0);
  std::vector<std::string> &events();
  // Runs in run() after the beacon, right before the session (once).
  void before_session(std::function<void()> f);
  uint32_t crc32(const std::vector<uint8_t> &d);
}
