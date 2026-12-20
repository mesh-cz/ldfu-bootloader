// LDFU simulator: the world (world.h). MIT License, see LICENSE.
#include "world.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>

#include "sim_bl.h"
#include "sim_hw.h"
#include "stub/nrf.h"
#include "stub/nrf_mbr.h"
#include "stub/dfu_types.h"
#include "../../src/ldfu/ldfu_params.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

extern "C" {
uint64_t    sim_bl_now;   // repeater clock, microseconds
sim_ficr_t  sim_ficr;
sim_uicr_t  sim_uicr;
sim_power_t sim_power;
}

namespace
{
  const uint64_t NEVER    = ~(uint64_t) 0;
  const uint64_t STEP_US  = 1000;    // one pass of the repeater main loop when nothing happens
  const uint64_t BOOT_US  = 30000;   // reset to main loop
  const uint64_t KEEP_US  = 3000000; // frames stay this long after both sides saw them

  struct Frame
  {
    uint64_t t0, t1;
    int      src;
    uint32_t freq;
    std::vector<uint8_t> d;
    bool     lost;
    bool     done;        // the receiver side has looked at it
  };

  std::deque<Frame> s_air;
  uint64_t s_now;                 // world clock (the updater's)
  std::mt19937 s_rng;
  world::Link  s_link;
  world::Stats s_stats;
  std::vector<std::string> s_log;
  std::vector<std::pair<uint64_t, uint64_t>> s_outages;
  std::function<bool(int, const uint8_t *, size_t)> s_drop;
  std::function<void(int, std::vector<uint8_t> &)> s_tamper;

  // repeater
  bool     s_bl_rx_on;
  uint64_t s_bl_rx_since;
  std::vector<uint8_t> s_bl_slot;
  bool     s_bl_slot_full;
  uint64_t s_power_on_at = NEVER;
  uint64_t s_cut_at = NEVER;
  uint32_t s_cut_off_ms;
  std::function<bool(int, uint32_t)> s_cut_flash;
  uint32_t s_cut_flash_off_ms;
  bool     s_pending_reset;       // chip reset asked from inside the repeater code

  // updater radio
  uint32_t s_upd_freq = 869525000u;
  std::vector<uint8_t> s_upd_slot;
  bool     s_upd_slot_full;
  int8_t   s_upd_slot_rssi;

  bool     s_mapped;

  void map_memory()
  {
    if (s_mapped) return;
    struct { uint32_t base, size; } const regions[] = {
      { SIM_RAM_BASE, SIM_RAM_SIZE }, { SIM_FLASH_BASE, SIM_FLASH_SIZE },
    };
    for (auto const &r : regions)
    {
#if defined(_WIN32)
      void *p = VirtualAlloc((void *)(uintptr_t) r.base, r.size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE MAP_FIXED
#endif
      void *p = mmap((void *)(uintptr_t) r.base, r.size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
      if (p == MAP_FAILED) p = nullptr;
#endif
      if (p != (void *)(uintptr_t) r.base)
      {
        fprintf(stderr, "sim: cannot map 0x%08lX (%lu bytes)\n", (unsigned long) r.base, (unsigned long) r.size);
        exit(2);
      }
    }
    s_mapped = true;
  }

  uint8_t *ram()   { return (uint8_t *)(uintptr_t) SIM_RAM_BASE; }
  uint8_t *flash() { return (uint8_t *)(uintptr_t) SIM_FLASH_BASE; }

  uint64_t airtime_us(size_t len)
  {
    // preamble 4 + sync word 2 + length 1 + payload + CRC 2 bytes at 50 kbit/s
    return (uint64_t)(len + 9) * 160u;
  }

  bool in_outage(uint64_t t0, uint64_t t1)
  {
    for (auto const &o : s_outages)
      if (t0 < o.second && t1 > o.first) return true;
    return false;
  }

  bool chance(double p)
  {
    return p > 0 && std::uniform_real_distribution<double>(0, 1)(s_rng) < p;
  }

  void put_on_air(int src, uint64_t t0, const uint8_t *buf, size_t len, uint32_t freq)
  {
    Frame f;
    f.t0   = t0;
    f.t1   = t0 + airtime_us(len);
    f.src  = src;
    f.freq = freq;
    f.d.assign(buf, buf + len);
    if (s_tamper) s_tamper(src, f.d);
    f.done = false;
    double const loss = (src == world::FROM_UPD) ? s_link.loss_up : s_link.loss_down;
    f.lost = chance(loss) || in_outage(f.t0, f.t1) || (s_drop && s_drop(src, buf, len));
    s_stats.frames[src][buf[0]]++;
    if (f.lost) s_stats.lost[src]++;
    s_air.push_back(f);
  }

  bool transmitting(int src, uint64_t t0, uint64_t t1)
  {
    for (auto const &f : s_air)
      if (f.src == src && f.t0 < t1 && f.t1 > t0) return true;
    return false;
  }

  void prune()
  {
    uint64_t const oldest = std::min(s_now, sim_bl_now);
    while (!s_air.empty())
    {
      Frame const &f = s_air.front();
      bool const seen = f.done || (f.src == world::FROM_UPD && sim_bl_mode != SIM_BL_DFU);
      if (!seen || f.t1 + KEEP_US > oldest) break;
      s_air.pop_front();
    }
  }

  void ram_garbage()
  {
    for (uint32_t i = 0; i < SIM_RAM_SIZE; i += 4)
    {
      uint32_t const v = s_rng();
      memcpy(ram() + i, &v, 4);
    }
  }

  void bl_radio_off()
  {
    s_bl_rx_on = false;
    s_bl_slot_full = false;
  }

  void power_cut_now(uint32_t off_ms, const char *why)
  {
    s_stats.power_cuts++;
    char m[96];
    snprintf(m, sizeof(m), "%8.3f s power cut (%s), back in %lu ms", sim_bl_now / 1e6, why, (unsigned long) off_ms);
    s_log.push_back(m);
    sim_bl_mode = SIM_BL_OFF;
    bl_radio_off();
    s_cut_at = NEVER;
    s_power_on_at = sim_bl_now + (uint64_t) off_ms * 1000u;
  }

  void boot(bool power_on)
  {
    if (power_on)
    {
      ram_garbage();
      sim_power.GPREGRET = 0;
    }
    bl_radio_off();
    sim_bl_now += BOOT_US;
    sim_bl_mode = SIM_BL_OFF;
    if (sim_bl_boot() != 0) return;   // cut short: the mode is set already
    char m[96];
    if (sim_bl_mode == SIM_BL_APP)
    {
      s_stats.boots_app++;
      snprintf(m, sizeof(m), "%8.3f s start: application", sim_bl_now / 1e6);
    }
    else
    {
      s_stats.boots_dfu++;
      snprintf(m, sizeof(m), "%8.3f s start: radio DFU, %s, %.3f MHz", sim_bl_now / 1e6,
               sim_bl_token_required() ? "token" : "no token", sim_bl_freq_hz() / 1e6);
    }
    s_log.push_back(m);
  }

  // A power cut that falls inside [sim_bl_now, sim_bl_now + us): returns true
  // after moving the clock to it and cutting.
  bool cut_within(uint64_t us)
  {
    if (s_cut_at == NEVER || s_cut_at >= sim_bl_now + us) return false;
    if (s_cut_at > sim_bl_now) sim_bl_now = s_cut_at;
    power_cut_now(s_cut_off_ms, "timed");
    return true;
  }
}

//--------------------------------------------------------------------+
// Repeater hooks (sim_hw.h)
//--------------------------------------------------------------------+
extern "C" void sim_bl_spend_us(uint32_t us)
{
  if (cut_within(us)) sim_bl_unwind();
  sim_bl_now += us;
}

extern "C" void sim_flash_page_erase(uint32_t addr)
{
  if (addr < SIM_FLASH_BASE || addr >= SIM_FLASH_BASE + SIM_FLASH_SIZE || (addr & (SIM_PAGE_SIZE - 1)))
    sim_fatal("page erase outside the flash", addr, __FILE__, __LINE__);
  uint8_t *p = (uint8_t *)(uintptr_t) addr;
  bool const hook  = s_cut_flash && s_cut_flash(0, addr);
  bool const timed = !hook && cut_within(SIM_PAGE_ERASE_US);   // cuts itself
  if (hook || timed)
  {
    // Half erased: some words 0xFFFFFFFF, the rest as before or garbage.
    for (uint32_t i = 0; i < SIM_PAGE_SIZE; i += 4)
    {
      uint32_t const r = s_rng();
      if (r & 1) memset(p + i, 0xFF, 4);
      else if (r & 2) memcpy(p + i, &r, 4);
    }
    if (hook)
    {
      sim_bl_now += SIM_PAGE_ERASE_US / 2;
      s_cut_flash = nullptr;
      power_cut_now(s_cut_flash_off_ms, "during a page erase");
    }
    sim_bl_unwind();
  }
  memset(p, 0xFF, SIM_PAGE_SIZE);
  sim_bl_now += SIM_PAGE_ERASE_US;
  s_stats.bl_busy_us += SIM_PAGE_ERASE_US;
}

extern "C" void sim_flash_word_write(uint32_t addr, uint32_t value)
{
  if (addr < SIM_FLASH_BASE || addr + 4 > SIM_FLASH_BASE + SIM_FLASH_SIZE || (addr & 3))
    sim_fatal("word write outside the flash", addr, __FILE__, __LINE__);
  uint32_t *w = (uint32_t *)(uintptr_t) addr;
  bool const hook  = s_cut_flash && s_cut_flash(1, addr);
  bool const timed = !hook && cut_within(SIM_WORD_WRITE_US);
  if (hook || timed)
  {
    *w &= value | (uint32_t) s_rng();   // some bits written
    if (hook)
    {
      s_cut_flash = nullptr;
      power_cut_now(s_cut_flash_off_ms, "during a flash write");
    }
    sim_bl_unwind();
  }
  *w &= value;   // NOR flash: a write only clears bits
  sim_bl_now += SIM_WORD_WRITE_US;
  s_stats.bl_busy_us += SIM_WORD_WRITE_US;
}

extern "C" int sim_bl_radio_send(uint8_t const *buf, size_t len)
{
  uint64_t const air = airtime_us(len);
  if (cut_within(air)) sim_bl_unwind();
  put_on_air(world::FROM_BL, sim_bl_now, buf, len, sim_bl_freq);
  sim_bl_now += air + 200;   // + mode switches
  return 0;
}

extern "C" void sim_bl_radio_rx_start(void)
{
  if (!s_bl_rx_on)
  {
    s_bl_rx_on = true;
    s_bl_rx_since = sim_bl_now;
  }
}

extern "C" void sim_bl_radio_sleep(void)
{
  bl_radio_off();
}

extern "C" int sim_bl_radio_poll(uint8_t *buf, size_t cap, size_t *len, int8_t *rssi)
{
  for (auto &f : s_air)
  {
    if (f.src != world::FROM_UPD || f.done || f.t1 > sim_bl_now) continue;
    f.done = true;
    if (f.lost || !s_bl_rx_on || f.t0 < s_bl_rx_since || f.freq != sim_bl_freq) continue;
    if (transmitting(world::FROM_BL, f.t0, f.t1)) continue;   // half duplex
    s_bl_slot = f.d;                                          // the SX1262 buffer: the newest frame
    s_bl_slot_full = true;
  }
  if (!s_bl_slot_full || s_bl_slot.size() > cap) return 1;    // LDFU_RADIO_PENDING
  memcpy(buf, s_bl_slot.data(), s_bl_slot.size());
  *len = s_bl_slot.size();
  if (rssi) *rssi = s_link.rssi_up;
  s_bl_slot_full = false;
  return 0;                                                   // LDFU_RADIO_DONE
}

extern "C" void sim_fatal(char const *what, uint32_t code, char const *file, int line)
{
  s_stats.fatal++;
  char m[256];
  snprintf(m, sizeof(m), "%8.3f s FATAL %s (0x%lX) at %s:%d, chip reset", sim_bl_now / 1e6, what,
           (unsigned long) code, file, line);
  s_log.push_back(m);
  sim_bl_mode = SIM_BL_OFF;
  s_pending_reset = true;
  sim_bl_unwind();
}

extern "C" void sim_random(uint8_t *out, size_t len)
{
  while (len--) *out++ = (uint8_t) s_rng();
}

extern "C" void sim_led_state(uint32_t state)
{
  (void) state;
}

// The MBR: COPY_BL copies the staged bootloader and starts it (a reset here).
extern "C" uint32_t sd_mbr_command(sd_mbr_command_t *c)
{
  switch (c->command)
  {
    case SD_MBR_COMMAND_COMPARE:
      return memcmp(c->params.compare.ptr1, c->params.compare.ptr2, c->params.compare.len * 4) == 0
               ? NRF_SUCCESS : NRF_ERROR_NULL;

    case SD_MBR_COMMAND_COPY_BL:
    {
      uint32_t const len = c->params.copy_bl.bl_len * 4;
      uint8_t *src = (uint8_t *) c->params.copy_bl.bl_src;
      uint32_t const dst = BOOTLOADER_REGION_START;
      if (len == 0 || len > DFU_BL_IMAGE_MAX_SIZE) return NRF_ERROR_INVALID_LENGTH;
      std::vector<uint8_t> img(src, src + len);
      for (uint32_t a = dst; a < dst + len; a += SIM_PAGE_SIZE) sim_flash_page_erase(a);
      for (uint32_t i = 0; i < len; i += 4)
      {
        uint32_t v;
        memcpy(&v, &img[i], 4);
        sim_flash_word_write(dst + i, v);
      }
      s_stats.bl_copies++;
      char m[96];
      snprintf(m, sizeof(m), "%8.3f s MBR: bootloader copied (%lu bytes), reset", sim_bl_now / 1e6, (unsigned long) len);
      s_log.push_back(m);
      sim_bl_mode = SIM_BL_OFF;
      s_pending_reset = true;
      sim_bl_unwind();
      return NRF_SUCCESS;
    }

    default:
      return NRF_ERROR_NOT_SUPPORTED;
  }
}

//--------------------------------------------------------------------+
// World
//--------------------------------------------------------------------+
void world::reset(uint32_t seed)
{
  map_memory();
  memset(flash(), 0xFF, SIM_FLASH_SIZE);
  memset(ram(), 0, SIM_RAM_SIZE);
  s_air.clear();
  s_now = 0;
  sim_bl_now = 0;
  s_rng.seed(seed);
  s_link = Link();
  memset(&s_stats, 0, sizeof(s_stats));
  s_log.clear();
  s_outages.clear();
  s_drop = nullptr;
  s_tamper = nullptr;
  s_bl_rx_on = false;
  s_bl_slot_full = false;
  s_power_on_at = NEVER;
  s_cut_at = NEVER;
  s_cut_flash = nullptr;
  s_pending_reset = false;
  s_upd_freq = 869525000u;
  s_upd_slot_full = false;
  sim_bl_mode = SIM_BL_OFF;
  sim_bl_buttons = false;

  // Chip: device address (the LDFU id), MBR words of the bootloader address
  sim_ficr.DEVICEADDR[0] = 0x7A51C0DEu;
  sim_ficr.DEVICEID[0]   = 0x12345678u ^ seed;
  sim_ficr.DEVICEID[1]   = 0x9ABCDEF0u;
  memset(&sim_uicr, 0xFF, sizeof(sim_uicr));
  memset(&sim_power, 0, sizeof(sim_power));
  uint32_t const mbr[2] = { BOOTLOADER_REGION_START, BOOTLOADER_MBR_PARAMS_PAGE_ADDRESS };
  flash_write(MBR_BOOTLOADER_ADDR, mbr, sizeof(mbr));
}

uint64_t world::now_us() { return s_now; }
uint32_t world::now_ms() { return (uint32_t)(s_now / 1000u); }

void world::advance_to(uint64_t t)
{
  for (;;)
  {
    if (s_pending_reset)
    {
      s_pending_reset = false;
      boot(false);
      continue;
    }
    if (sim_bl_mode == SIM_BL_OFF)
    {
      if (s_power_on_at != NEVER && s_power_on_at <= t)
      {
        sim_bl_now = std::max(sim_bl_now, s_power_on_at);
        s_power_on_at = NEVER;
        boot(true);
        continue;
      }
      sim_bl_now = std::max(sim_bl_now, t);
      break;
    }
    if (sim_bl_now >= t) break;
    if (s_cut_at != NEVER && s_cut_at <= t && s_cut_at <= sim_bl_now + STEP_US)
    {
      sim_bl_now = std::max(sim_bl_now, s_cut_at);
      power_cut_now(s_cut_off_ms, "timed");
      continue;
    }
    if (sim_bl_mode == SIM_BL_APP)
    {
      // The application runs; the repeater is silent on the LDFU channel.
      uint64_t const until = (s_cut_at != NEVER && s_cut_at < t) ? s_cut_at : t;
      sim_bl_now = std::max(sim_bl_now, until);
      continue;
    }
    uint64_t const before = sim_bl_now;
    int const r = sim_bl_step();
    if (r == 1)
    {
      boot(false);   // main.c: NVIC_SystemReset() after radio DFU
      continue;
    }
    if (r == 0 && sim_bl_now == before) sim_bl_now += STEP_US;
  }
  s_now = std::max(s_now, t);
  prune();
}

void world::advance_ms(uint32_t ms) { advance_to(s_now + (uint64_t) ms * 1000u); }

world::Link &world::link() { return s_link; }
world::Stats &world::stats() { return s_stats; }
std::vector<std::string> &world::log() { return s_log; }

void world::add_outage(uint32_t from_ms, uint32_t to_ms)
{
  s_outages.push_back({ (uint64_t) from_ms * 1000u, (uint64_t) to_ms * 1000u });
}

void world::set_drop_filter(std::function<bool(int, const uint8_t *, size_t)> f) { s_drop = f; }
void world::set_tamper(std::function<void(int, std::vector<uint8_t> &)> f) { s_tamper = f; }

void world::power_on()
{
  sim_bl_now = std::max(sim_bl_now, s_now);
  s_power_on_at = sim_bl_now;
  advance_to(s_now);
}

void world::power_cut_at(uint32_t at_ms, uint32_t off_ms)
{
  s_cut_at = (uint64_t) at_ms * 1000u;
  s_cut_off_ms = off_ms;
}

void world::power_cut_on_flash(std::function<bool(int, uint32_t)> f, uint32_t off_ms)
{
  s_cut_flash = f;
  s_cut_flash_off_ms = off_ms;
}

void world::set_buttons(bool held) { sim_bl_buttons = held; }

void world::app_start_ldfu_ota(const uint8_t token[8], uint32_t freq_hz, bool power_cycle)
{
  advance_to(s_now);
  if (sim_bl_mode != SIM_BL_APP)
  {
    s_log.push_back("start ldfu ota: the application does not run, ignored");
    return;
  }
  // Request slot: the first free one, magic last (LdfuHandover.h)
  uint32_t const area = BOOTLOADER_SETTINGS_ADDRESS + LDFU_REQUEST_OFFSET;
  for (uint32_t i = 0; i < LDFU_REQUEST_SLOTS; i++)
  {
    uint32_t const a = area + i * LDFU_REQUEST_SLOT;
    bool free = true;
    for (uint32_t k = 0; k < LDFU_REQUEST_SLOT; k += 4) free = free && flash_word(a + k) == 0xFFFFFFFFu;
    if (!free) continue;
    ldfu_request_t r;
    r.magic = LDFU_REQUEST_MAGIC;
    r.freq_hz = freq_hz;
    memcpy(r.token, token, 8);
    // CRC32 of the fields before crc
    uint32_t crc = 0xFFFFFFFFu;
    const uint8_t *p = (const uint8_t *) &r;
    for (size_t n = offsetof(ldfu_request_t, crc); n--;)
    {
      crc ^= *p++;
      for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    r.crc = ~crc;
    uint32_t w[5];
    memcpy(w, &r, sizeof(w));
    for (int k = 1; k < 5; k++) *(uint32_t *)(uintptr_t)(a + 4 * k) &= w[k];
    *(uint32_t *)(uintptr_t) a &= w[0];
    break;
  }
  // Hand-over block and GPREGRET
  ldfu_params_t *pp = (ldfu_params_t *)(uintptr_t) LDFU_PARAMS_ADDR;
  pp->magic = LDFU_PARAMS_MAGIC;
  pp->freq_hz = freq_hz;
  memcpy(pp->token, token, 8);
  pp->check = ldfu_params_check(pp);
  sim_power.GPREGRET = 0xA8;

  char m[96];
  snprintf(m, sizeof(m), "%8.3f s application: start ldfu ota %.3f%s", sim_bl_now / 1e6, freq_hz / 1e6,
           power_cycle ? " (then a power-on reset)" : "");
  s_log.push_back(m);
  sim_bl_mode = SIM_BL_OFF;
  if (power_cycle) s_power_on_at = sim_bl_now + 500000u;
  else s_pending_reset = true;
  advance_to(s_now);
}

void world::flash_write(uint32_t addr, const void *data, size_t len)
{
  memcpy((void *)(uintptr_t) addr, data, len);
}

void world::flash_read(uint32_t addr, void *data, size_t len)
{
  memcpy(data, (const void *)(uintptr_t) addr, len);
}

uint32_t world::flash_word(uint32_t addr)
{
  uint32_t v;
  memcpy(&v, (const void *)(uintptr_t) addr, 4);
  return v;
}

//--------------------------------------------------------------------+
// Updater radio
//--------------------------------------------------------------------+
void world::upd_send(const uint8_t *buf, size_t len)
{
  advance_to(s_now);
  uint64_t const t0 = s_now + 300;   // SPI, mode switch
  put_on_air(FROM_UPD, t0, buf, len, s_upd_freq);
  advance_to(t0 + airtime_us(len) + 200);
}

int world::upd_poll(uint8_t *buf, size_t cap, int8_t *rssi)
{
  for (auto &f : s_air)
  {
    if (f.src != FROM_BL || f.done || f.t1 > s_now) continue;
    f.done = true;
    if (f.lost || f.freq != s_upd_freq) continue;
    if (transmitting(FROM_UPD, f.t0, f.t1)) continue;
    s_upd_slot = f.d;
    s_upd_slot_full = true;
    s_upd_slot_rssi = s_link.rssi_down;
  }
  if (!s_upd_slot_full || s_upd_slot.size() > cap) return 0;
  memcpy(buf, s_upd_slot.data(), s_upd_slot.size());
  if (rssi) *rssi = s_upd_slot_rssi;
  s_upd_slot_full = false;
  return (int) s_upd_slot.size();
}

void world::upd_set_freq(uint32_t hz) { s_upd_freq = hz; }
uint32_t world::upd_freq() { return s_upd_freq; }
uint32_t world::random_u32() { return s_rng(); }
