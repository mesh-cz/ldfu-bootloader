#include "scan.h"
#include "config.h"
#include "display.h"
#include "radio.h"
#include "util.h"

#include <Arduino.h>

#define MAX_REPEATERS 16
#define MAX_PLAN      6
#define BEACON_LEN    23   // v1; v2 adds the nonce
#define BEACON_V2_LEN 31

static scan::Repeater s_rep[MAX_REPEATERS];
static uint32_t       s_plan[MAX_PLAN];
static size_t         s_plan_n;
static size_t         s_plan_i;
static uint32_t       s_dwell_start;

static void add_plan(uint32_t hz)
{
  for (size_t i = 0; i < s_plan_n; i++)
    if (s_plan[i] == hz) return;
  if (s_plan_n < MAX_PLAN) s_plan[s_plan_n++] = hz;
}

void scan::begin()
{
  clear();
}

void scan::set_plan(uint32_t configured, const uint32_t *extra, size_t n_extra)
{
  s_plan_n = 0;
  add_plan(configured);
  add_plan(LDFU_DEFAULT_FREQ_HZ);
  for (size_t i = 0; i < n_extra; i++) add_plan(extra[i]);
  s_plan_i = 0;
  s_dwell_start = millis();
  radio::set_freq(s_plan[0]);
}

void scan::resume()
{
  s_dwell_start = millis();
  radio::set_freq(s_plan[s_plan_i]);
}

static void emit_repeater(const scan::Repeater &r)
{
  emit("{\"ev\":\"beacon\",\"id\":\"%08lX\",\"board\":%u,\"bl\":\"%lu.%lu.%lu\",\"flags\":%u,"
       "\"rssi\":%d,\"rrssi\":%d,\"freq\":%lu,\"chunk\":%u,\"window\":%u,"
       "\"susp_crc\":\"%08lX\",\"susp_size\":%lu,\"susp_next\":%u,\"proto\":%u,\"age\":%lu}",
       (unsigned long) r.id, r.board,
       (unsigned long)((r.bl_version >> 16) & 0xFF), (unsigned long)((r.bl_version >> 8) & 0xFF),
       (unsigned long)(r.bl_version & 0xFF), r.flags, r.rssi, r.rssi_remote, (unsigned long) r.freq,
       r.chunk, r.window, (unsigned long) r.susp_crc, (unsigned long) r.susp_size, r.susp_next,
       r.proto, (unsigned long)((millis() - r.seen_ms) / 1000));
}

void scan::handle_frame(const uint8_t *f, size_t len, int8_t rssi)
{
  if (len < LDFU_HDR_LEN + BEACON_LEN || f[0] != T_BEACON) return;
  const uint8_t *p = f + LDFU_HDR_LEN;
  uint8_t const proto = p[0];
  if (proto != 1 && !(proto == 2 && len >= LDFU_HDR_LEN + BEACON_V2_LEN)) return;

  uint32_t const id = rd32(f + 2);
  // Same id, else a free slot, else the one heard longest ago.
  Repeater *slot = nullptr;
  for (auto &r : s_rep)
    if (r.id == id) { slot = &r; break; }
  for (auto &r : s_rep)
    if (!slot && r.id == 0) slot = &r;
  if (!slot || slot->id != id) display::wake();   // a repeater not in the table yet
  if (!slot)
  {
    slot = &s_rep[0];
    for (auto &r : s_rep)
      if (r.seen_ms < slot->seen_ms) slot = &r;
  }

  slot->id          = id;
  slot->board       = rd16(p + 1);
  slot->bl_version  = rd32(p + 3);
  slot->flags       = p[7];
  slot->chunk       = p[8];
  slot->window      = p[9];
  slot->susp_crc    = rd32(p + 10);
  slot->susp_size   = rd32(p + 14);
  slot->susp_next   = rd16(p + 18);
  slot->rssi_remote = (int8_t) p[22];
  slot->rssi        = rssi;
  slot->freq        = radio::freq();
  slot->seen_ms     = millis();
  slot->proto       = proto;
  if (proto >= 2) memcpy(slot->nonce, p + 23, LDFU_NONCE_LEN);
  emit_repeater(*slot);
}

void scan::task()
{
  uint8_t f[LDFU_MAX_FRAME];
  int8_t rssi = 0;
  int const n = radio::poll(f, sizeof(f), &rssi);
  if (n > 0) handle_frame(f, (size_t) n, rssi);

  if (s_plan_n > 1 && millis() - s_dwell_start >= LDFU_SCAN_DWELL_MS)
  {
    s_plan_i = (s_plan_i + 1) % s_plan_n;
    s_dwell_start = millis();
    radio::set_freq(s_plan[s_plan_i]);
  }
}

const scan::Repeater *scan::find(uint32_t id)
{
  for (auto &r : s_rep)
    if (r.id == id && id != 0) return &r;
  return nullptr;
}

size_t scan::recent(const Repeater **out, size_t max)
{
  size_t n = 0;
  for (auto &r : s_rep)
  {
    if (r.id == 0) continue;
    size_t i = n < max ? n++ : max;   // insertion sort, newest first
    while (i > 0 && out[i - 1]->seen_ms < r.seen_ms)
    {
      if (i < max) out[i] = out[i - 1];
      i--;
    }
    if (i < max) out[i] = &r;
  }
  return n;
}

void scan::list()
{
  for (auto &r : s_rep)
    if (r.id != 0) emit_repeater(r);
  emit("{\"ev\":\"list_end\"}");
}

void scan::clear()
{
  memset(s_rep, 0, sizeof(s_rep));
}
