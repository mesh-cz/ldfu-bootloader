// LDFU simulator: the updater environment (upd_env.h) and the modules the
// session code calls: radio, store, display, history, emit (scan.cpp is the
// real one).
// MIT License, see LICENSE.
#include "upd_env.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>

#include "world.h"
#include "updater/config.h"
#include "updater/display.h"
#include "updater/history.h"
#include "updater/radio.h"
#include "updater/scan.h"
#include "updater/session.h"
#include "updater/store.h"
#include "updater/util.h"

namespace
{
  std::map<int, upd::Firmware> s_fw;
  std::vector<std::string> s_events;
  uint64_t s_cancel_at;
  bool     s_have_history;
  history::Entry s_last;
  std::string s_last_msg;
  std::function<void()> s_before;
}

//--------------------------------------------------------------------+
// Arduino
//--------------------------------------------------------------------+
uint32_t millis() { return world::now_ms(); }
void delay(uint32_t ms) { world::advance_ms(ms); }
long random(long lo, long hi) { return hi > lo ? lo + (long)(world::random_u32() % (uint32_t)(hi - lo)) : lo; }

//--------------------------------------------------------------------+
// util.h
//--------------------------------------------------------------------+
void emit(const char *fmt, ...)
{
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  s_events.push_back(buf);
}

void emit_error(const char *msg) { emit("{\"ev\":\"error\",\"msg\":\"%s\"}", msg); }

uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
  crc = ~crc;
  while (len--)
  {
    crc ^= *data++;
    for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

//--------------------------------------------------------------------+
// radio.h
//--------------------------------------------------------------------+
bool radio::init(uint32_t f, int8_t, bool) { world::upd_set_freq(f); return true; }
bool radio::set_freq(uint32_t f) { world::upd_set_freq(f); return true; }
uint32_t radio::freq() { return world::upd_freq(); }
bool radio::set_power(int8_t) { return true; }
void radio::set_lna(bool) { }
bool radio::send(const uint8_t *buf, size_t len) { world::upd_send(buf, len); return true; }
int  radio::poll(uint8_t *buf, size_t cap, int8_t *rssi) { return world::upd_poll(buf, cap, rssi); }
float radio::rssi_now() { return -120.0f; }
const char *radio::fem_name() { return "none"; }
void radio::shutdown() { }

//--------------------------------------------------------------------+
// store.h
//--------------------------------------------------------------------+
bool store::info(uint8_t slot, Info *out)
{
  *out = Info();
  auto it = s_fw.find(slot);
  if (it == s_fw.end()) return false;
  out->present    = true;
  out->slot       = slot;
  out->size       = (uint32_t) it->second.bin.size();
  out->crc        = it->second.crc_override ? it->second.crc_override : upd::crc32(it->second.bin);
  out->dat_len    = (uint32_t) it->second.dat.size();
  out->bootloader = it->second.bootloader;
  snprintf(out->name, sizeof(out->name), "%s", it->second.name.c_str());
  return true;
}

size_t store::read_bin(uint8_t slot, uint32_t offset, uint8_t *buf, size_t len)
{
  auto it = s_fw.find(slot);
  if (it == s_fw.end() || offset >= it->second.bin.size()) return 0;
  size_t const n = std::min(len, it->second.bin.size() - offset);
  memcpy(buf, &it->second.bin[offset], n);
  return n;
}

size_t store::read_dat(uint8_t slot, uint8_t *buf, size_t cap)
{
  auto it = s_fw.find(slot);
  if (it == s_fw.end() || it->second.dat.size() > cap) return 0;
  memcpy(buf, it->second.dat.data(), it->second.dat.size());
  return it->second.dat.size();
}

//--------------------------------------------------------------------+
// display.h, history.h
//--------------------------------------------------------------------+
void display::session_start(uint32_t, uint32_t, uint32_t, const char *) { }
void display::session_progress(const char *, uint32_t, uint32_t, int, int, uint32_t) { }
void display::session_done(bool, const char *) { }
void display::wake() { }

void history::add(const Entry &e)
{
  s_have_history = true;
  s_last = e;
  s_last_msg = e.msg ? e.msg : "";
}

//--------------------------------------------------------------------+
// Harness
//--------------------------------------------------------------------+
void upd::reset()
{
  s_fw.clear();
  s_events.clear();
  scan::clear();
  s_before = nullptr;
  s_cancel_at = 0;
}

int upd::add_firmware(const Firmware &fw)
{
  int const slot = (int) s_fw.size() + 1;
  s_fw[slot] = fw;
  return slot;
}

std::vector<std::string> &upd::events() { return s_events; }

void upd::before_session(std::function<void()> f) { s_before = f; }

uint32_t upd::crc32(const std::vector<uint8_t> &d)
{
  return crc32_update(0, d.data(), d.size());
}

upd::Beacon upd::wait_beacon(uint32_t timeout_ms)
{
  Beacon b;
  uint32_t const t0 = millis();
  uint8_t f[LDFU_MAX_FRAME];
  int8_t rssi = 0;
  while (millis() - t0 < timeout_ms)
  {
    int const n = radio::poll(f, sizeof(f), &rssi);
    if (n >= LDFU_HDR_LEN + 23 && f[0] == T_BEACON)
    {
      scan::handle_frame(f, (size_t) n, rssi);
      const scan::Repeater *r = scan::find(rd32(f + 2));
      if (r)
      {
        b.heard     = true;
        b.id        = r->id;
        b.board     = r->board;
        b.flags     = r->flags;
        b.susp_crc  = r->susp_crc;
        b.susp_size = r->susp_size;
        b.susp_next = r->susp_next;
        return b;
      }
    }
    delay(2);
  }
  return b;
}

static bool cancel_fn()
{
  return s_cancel_at && world::now_us() >= s_cancel_at;
}

upd::Result upd::run(int slot, const uint8_t token[8], uint32_t timeout_beacon_ms, uint32_t cancel_after_ms)
{
  Result res;
  Beacon const b = wait_beacon(timeout_beacon_ms);
  if (!b.heard)
  {
    res.msg = "no beacon";
    return res;
  }
  store::Info fw;
  store::info((uint8_t) slot, &fw);
  session::Params p = {};
  p.id   = b.id;
  p.freq = world::upd_freq();
  memcpy(p.token, token, 8);
  p.slot   = (uint8_t) slot;
  p.resume = (b.flags & 0x04) && b.susp_crc == fw.crc && b.susp_size == fw.size;   // as main.cpp
  s_cancel_at = cancel_after_ms ? world::now_us() + (uint64_t) cancel_after_ms * 1000u : 0;
  s_have_history = false;
  if (s_before) { auto f = s_before; s_before = nullptr; f(); }
  res.ran  = true;
  res.ok   = session::run(p, cancel_fn);
  res.msg  = s_have_history ? s_last_msg : "?";
  res.secs = s_have_history ? s_last.secs : 0;
  s_cancel_at = 0;
  return res;
}
