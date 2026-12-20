// LDFU simulator: the world, virtual time, the air between the updater and
// the repeater, power, flash. MIT License, see LICENSE.
//
// Time is virtual (microseconds). The updater code drives it: its delay()
// and blocking radio::send() advance the world, which runs the repeater
// (bl_unit.c) up to the same instant. The repeater keeps its own clock: a
// blocking step (page erase, flash write, its own transmission) puts it ahead
// of the world, which then waits for it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace world
{
  enum Src { FROM_BL = 0, FROM_UPD = 1 };

  struct Link
  {
    double loss_up   = 0;     // updater -> repeater, per frame
    double loss_down = 0;     // repeater -> updater
    int8_t rssi_up   = -84;   // as the repeater hears the updater
    int8_t rssi_down = -86;
  };

  struct Stats
  {
    unsigned frames[2][256];   // sent, by source and frame type
    unsigned lost[2];          // lost on the way (link, outage, drop filter)
    unsigned boots_app;        // starts that ended in the application
    unsigned boots_dfu;        // starts that ended in radio DFU
    unsigned power_cuts;
    unsigned fatal;            // APP_ERROR_CHECK and other chip resets by error
    unsigned bl_copies;        // MBR COPY_BL
    uint64_t bl_busy_us;       // flash erase + write time
  };

  // A new world: flash erased, time 0, repeater off. seed: loss and jitter.
  void reset(uint32_t seed);

  uint64_t now_us();
  uint32_t now_ms();
  void     advance_to(uint64_t t_us);
  void     advance_ms(uint32_t ms);

  Link  &link();
  Stats &stats();
  std::vector<std::string> &log();
  void   add_outage(uint32_t from_ms, uint32_t to_ms);   // no frame gets through either way
  // Drop a frame on purpose: return true to lose it (src, frame, length).
  void   set_drop_filter(std::function<bool(int, const uint8_t *, size_t)> f);
  // Someone else on the air: sees every frame as it is sent (src, frame) and
  // may change what arrives (an attacker overpowering it).
  void   set_tamper(std::function<void(int, std::vector<uint8_t> &)> f);

  // Repeater power and resets
  void power_on();                                    // now
  void power_cut_at(uint32_t at_ms, uint32_t off_ms); // at a time, back after off_ms
  // Cut the power in the middle of a flash operation: op 0 page erase, 1 word
  // write; return true for the one to cut. Back after off_ms.
  void power_cut_on_flash(std::function<bool(int op, uint32_t addr)> f, uint32_t off_ms);
  void set_buttons(bool held);                        // DFU + FRESET at the next start
  // The application's `start ldfu ota [freq]`: request slot in flash, hand-over
  // block in RAM, GPREGRET 0xA8, reset. power_cycle: a power-on reset follows
  // instead (RAM and GPREGRET lost, only the flash request stays).
  void app_start_ldfu_ota(const uint8_t token[8], uint32_t freq_hz, bool power_cycle = false);

  // Flash, for setting up and checking (no time, no wear)
  void     flash_write(uint32_t addr, const void *data, size_t len);   // plain copy
  void     flash_read(uint32_t addr, void *data, size_t len);
  uint32_t flash_word(uint32_t addr);

  // The updater's radio (upd_env.cpp)
  void upd_send(const uint8_t *buf, size_t len);
  int  upd_poll(uint8_t *buf, size_t cap, int8_t *rssi);
  void upd_set_freq(uint32_t hz);
  uint32_t upd_freq();
  uint32_t random_u32();
}
