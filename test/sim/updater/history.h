// LDFU updater: the last updates (HIST_MAX) in LittleFS (/hist.txt), newest
// last in the file. One entry per update session: when (Unix time, 0 when the
// updater did not know the time yet), repeater id and board, firmware name and
// type, size, result, duration and the last signal both ways. The time comes
// from the `time` command (the web pages send it on connecting) or from NTP
// on a joined network.
#pragma once
#include <stdint.h>

#define HIST_MAX 30

namespace history
{
  struct Entry
  {
    uint32_t id;
    uint16_t board;
    const char *name;
    bool     bootloader;
    uint32_t size;
    bool     ok;
    const char *msg;
    uint32_t secs;
    int      rssi;
    int      rrssi;
  };

  void     add(const Entry &e);
  void     list();                  // emits "hist" per entry (newest first), then "hist_end"
  void     clear();
  void     set_time(uint32_t unix_s);
  uint32_t now();                   // Unix time, 0 when unknown
}
