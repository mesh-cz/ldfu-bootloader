#include "session.h"
#include "config.h"
#include "display.h"
#include "history.h"
#include "ldfu_sha256.h"
#include "radio.h"
#include "scan.h"
#include "store.h"
#include "util.h"

#include <Arduino.h>

namespace
{
  struct Ack
  {
    uint8_t  status;
    uint8_t  session;
    uint32_t base;          // next chunk expected in order
    uint32_t bitmap;        // bit i: chunk base + 1 + i is buffered
    uint32_t hold_ms;
    int8_t   rssi_remote;   // our frame as heard by the repeater
    int8_t   rssi;          // the ACK as heard by us
    bool     has_nonce;     // v2 ACK: the repeater's current nonce
    uint8_t  nonce[LDFU_NONCE_LEN];
  };

  session::CancelFn s_cancel_fn;
  bool     s_cancelled;
  uint32_t s_target;
  uint8_t  s_session;
  uint16_t s_ctl_seq;       // seq of START, POLL, FINISH, ABORT: from 0xF000, above any chunk index
  uint32_t s_last_ack;
  // for the history entry (history.h)
  uint32_t s_t0;
  uint16_t s_board;
  int      s_rssi, s_rrssi;
  store::Info s_fw;

  const char *status_name(uint8_t st)
  {
    static const char *const names[] = {
      "OK", "BUSY_ERASE", "BAD_TOKEN", "BAD_STATE", "BAD_PARAM", "TOO_LARGE",
      "DFU_ERROR", "INCOMPLETE", "BAD_CRC", "INVALID_IMAGE",
    };
    return st < sizeof(names) / sizeof(names[0]) ? names[st] : "UNKNOWN_STATUS";
  }

  bool cancelled()
  {
    if (!s_cancelled && s_cancel_fn && s_cancel_fn()) s_cancelled = true;
    return s_cancelled;
  }

  void send_frame(uint8_t type, uint16_t seq, const uint8_t *payload, size_t len)
  {
    uint8_t f[LDFU_MAX_FRAME];
    f[0] = type;
    f[1] = (type == T_START) ? 0 : s_session;
    wr32(&f[2], s_target);
    wr16(&f[6], seq);
    if (len) memcpy(&f[LDFU_HDR_LEN], payload, len);
    radio::send(f, LDFU_HDR_LEN + len);
  }

  uint16_t next_ctl_seq()
  {
    uint16_t const seq = s_ctl_seq++;
    if (s_ctl_seq < 0xF000) s_ctl_seq = 0xF000;
    return seq;
  }

  // Other frames heard meanwhile go to the scanner (beacons of other repeaters).
  void pass_on(const uint8_t *f, int n, int8_t rssi)
  {
    if (n > 0) scan::handle_frame(f, (size_t) n, rssi);
  }

  // Waits for the ACK that echoes `seq`.
  bool wait_ack(uint16_t seq, uint32_t timeout_ms, Ack *a)
  {
    uint8_t f[LDFU_MAX_FRAME];
    int8_t rssi = 0;
    uint32_t const t0 = millis();
    while (millis() - t0 < timeout_ms)
    {
      int const n = radio::poll(f, sizeof(f), &rssi);
      if (n >= LDFU_HDR_LEN + 16 && f[0] == T_ACK && rd32(&f[2]) == s_target)
      {
        const uint8_t *p = &f[LDFU_HDR_LEN];
        if (rd16(&p[14]) != seq) continue;   // late answer to an earlier frame
        a->status      = p[0];
        a->session     = p[1];
        a->base        = rd16(&p[2]);
        a->bitmap      = rd32(&p[4]);
        a->hold_ms     = rd32(&p[8]);
        a->rssi_remote = (int8_t) p[12];
        a->rssi        = rssi;
        a->has_nonce   = n >= LDFU_HDR_LEN + 16 + LDFU_NONCE_LEN;
        if (a->has_nonce) memcpy(a->nonce, &p[16], LDFU_NONCE_LEN);
        s_last_ack = millis();
        return true;
      }
      pass_on(f, n, rssi);
      if (cancelled()) return false;
      delay(1);
    }
    return false;
  }

  // Waits `ms`, still serving the radio and the cancel request.
  bool idle(uint32_t ms)
  {
    uint8_t f[LDFU_MAX_FRAME];
    int8_t rssi = 0;
    uint32_t const t0 = millis();
    while (millis() - t0 < ms)
    {
      if (cancelled()) return false;
      pass_on(f, radio::poll(f, sizeof(f), &rssi), rssi);
      delay(2);
    }
    return true;
  }

  // Channel access: wait while the channel is busy, at most 1 s.
  void lbt()
  {
    uint32_t const t0 = millis();
    while (millis() - t0 < 1000 && radio::rssi_now() > LDFU_LBT_DBM) delay(random(20, 101));
  }

  bool request(uint8_t type, const uint8_t *payload, size_t len, uint32_t wait_ms, Ack *a)
  {
    lbt();
    uint16_t const seq = next_ctl_seq();
    send_frame(type, seq, payload, len);
    return wait_ack(seq, wait_ms, a);
  }

  // POLL until an ACK arrives: 10 tries, then one every 2 s, up to the session timeout.
  bool poll_ack(Ack *a)
  {
    for (int i = 0; millis() - s_last_ack < LDFU_SESSION_TIMEOUT_MS; i++)
    {
      if (cancelled()) return false;
      if (request(T_POLL, nullptr, 0, LDFU_ACK_WAIT_MS, a)) return true;
      if (i >= LDFU_POLL_TRIES && !idle(LDFU_POLL_PAUSE_MS)) return false;
    }
    return false;
  }

  void progress(const char *stage, uint32_t base, uint32_t total, const Ack *a)
  {
    if (a && (a->rssi || a->rssi_remote)) { s_rssi = a->rssi; s_rrssi = a->rssi_remote; }
    emit("{\"ev\":\"progress\",\"stage\":\"%s\",\"base\":%lu,\"total\":%lu,\"rssi\":%d,\"rrssi\":%d}",
         stage, (unsigned long) base, (unsigned long) total, a ? a->rssi : 0, a ? a->rssi_remote : 0);
    display::session_progress(stage, base, total, a ? a->rssi : 0, a ? a->rssi_remote : 0, 0);
  }

  bool done(bool ok, const char *msg)
  {
    emit("{\"ev\":\"done\",\"ok\":%s,\"id\":\"%08lX\",\"msg\":\"%s\"}", ok ? "true" : "false",
         (unsigned long) s_target, msg);
    display::session_done(ok, msg);
    history::Entry e = {};
    e.id         = s_target;
    e.board      = s_board;
    e.name       = s_fw.present ? s_fw.name : "";
    e.bootloader = s_fw.bootloader;
    e.size       = s_fw.size;
    e.ok         = ok;
    e.msg        = msg;
    e.secs       = (millis() - s_t0) / 1000;
    e.rssi       = s_rssi;
    e.rrssi      = s_rrssi;
    history::add(e);
    return ok;
  }

  bool abort_session(const char *msg)
  {
    Ack a;
    s_cancelled = false;   // the ABORT must go out even after a cancel request
    s_cancel_fn = nullptr;
    for (int i = 0; i < 3 && !request(T_ABORT, nullptr, 0, LDFU_ACK_WAIT_MS, &a); i++) {}
    return done(false, msg);
  }

  // SHA-256 of the stored image (START v2 carries it under the MAC).
  bool image_sha256(uint8_t slot, uint32_t size, uint8_t out[LDFU_SHA256_LEN])
  {
    ldfu_sha256_t c;
    ldfu_sha256_init(&c);
    uint8_t buf[1024];
    for (uint32_t off = 0; off < size;)
    {
      size_t const n = min((uint32_t) sizeof(buf), size - off);
      if (store::read_bin(slot, off, buf, n) != n) return false;
      ldfu_sha256_update(&c, buf, n);
      off += n;
    }
    ldfu_sha256_final(&c, out);
    return true;
  }

  // START v2 proof: HMAC-SHA256(token; nonce, repeater id, payload up to the
  // MAC), first LDFU_MAC_LEN bytes, written after the signed part.
  void sign_start(uint8_t *st, size_t signed_len, const uint8_t *token, const uint8_t *nonce)
  {
    uint8_t msg[LDFU_NONCE_LEN + 4 + 44 + LDFU_INIT_MAX];
    uint8_t h[LDFU_SHA256_LEN];
    memcpy(msg, nonce, LDFU_NONCE_LEN);
    wr32(&msg[LDFU_NONCE_LEN], s_target);
    memcpy(&msg[LDFU_NONCE_LEN + 4], st, signed_len);
    ldfu_hmac_sha256(token, LDFU_TOKEN_LEN, msg, LDFU_NONCE_LEN + 4 + signed_len, h);
    memcpy(&st[signed_len], h, LDFU_MAC_LEN);
  }

  // FINISH stayed unanswered: if the repeater no longer beacons, the image
  // was accepted and the application runs (its OK acknowledgement was lost).
  bool finish_unanswered()
  {
    uint8_t f[LDFU_MAX_FRAME];
    int8_t rssi = 0;
    uint32_t const t0 = millis();
    while (millis() - t0 < 10000)
    {
      int const n = radio::poll(f, sizeof(f), &rssi);
      if (n >= LDFU_HDR_LEN && f[0] == T_BEACON && rd32(&f[2]) == s_target)
      {
        pass_on(f, n, rssi);
        return done(false, "no answer to FINISH, the repeater still beacons");
      }
      pass_on(f, n, rssi);
      delay(2);
    }
    return done(true, "no answer to FINISH and no more beacons: probably updated");
  }
}

bool session::run(const Params &p, CancelFn cancel_fn)
{
  s_cancel_fn = cancel_fn;
  s_cancelled = false;
  s_target    = p.id;
  s_session   = 0;
  s_ctl_seq   = 0xF000;
  s_last_ack  = millis();
  s_t0        = millis();
  s_rssi = s_rrssi = 0;
  const scan::Repeater *rep = scan::find(p.id);
  s_board = rep ? rep->board : 0;
  if (rep) { s_rssi = rep->rssi; s_rrssi = rep->rssi_remote; }

  store::Info info;
  store::info(p.slot, &s_fw);
  if (!store::info(p.slot, &info)) return done(false, "no firmware stored");
  uint8_t init[LDFU_INIT_MAX];
  size_t const n_init = store::read_dat(p.slot, init, sizeof(init));
  if (n_init == 0 || n_init != info.dat_len) return done(false, "bad init packet");
  uint32_t const total = (info.size + LDFU_CHUNK_LEN - 1) / LDFU_CHUNK_LEN;

  radio::set_freq(p.freq);
  display::session_start(p.id, p.freq, total, info.name);

  // START (section 2.4). Version 2 (LDFU 1.1.0+): the token never goes on
  // air, START proves it with the nonce of the beacon and carries the SHA-256
  // of the image. Version 1 (LDFU 1.0.x): the token in clear.
  uint8_t const proto = rep ? rep->proto : 1;
  uint8_t const mode  = info.bootloader ? 0x02 : 0x04;   // bootloader or application
  uint8_t st[44 + LDFU_INIT_MAX + LDFU_MAC_LEN];
  size_t st_len;
  uint8_t nonce[LDFU_NONCE_LEN] = {};
  if (proto >= 2)
  {
    if (!image_sha256(p.slot, info.size, &st[11])) return done(false, "cannot read the stored firmware");
    st[0] = 2;
    st[1] = p.resume ? 0x01 : 0x00;
    st[2] = mode;
    wr32(&st[3], info.size);
    wr32(&st[7], info.crc);
    st[43] = (uint8_t) n_init;
    memcpy(&st[44], init, n_init);
    memcpy(nonce, rep->nonce, LDFU_NONCE_LEN);
    sign_start(st, 44 + n_init, p.token, nonce);
    st_len = 44 + n_init + LDFU_MAC_LEN;
  }
  else
  {
    st[0] = 1;
    st[1] = p.resume ? 0x01 : 0x00;
    memcpy(&st[2], p.token, LDFU_TOKEN_LEN);
    st[10] = mode;
    wr32(&st[11], info.size);
    wr32(&st[15], info.crc);
    st[19] = (uint8_t) n_init;
    memcpy(&st[20], init, n_init);
    st_len = 20 + n_init;
  }

  Ack a;
  bool got = false;
  progress("start", 0, total, nullptr);
  // v2: a nonce the repeater has used up meanwhile (another START, its reset)
  // gives BAD_TOKEN with a new nonce in the ACK: prove it again with that one.
  // A wrong token gives BAD_TOKEN with the same nonce.
  for (int round = 0; round < 3; round++)
  {
    got = false;
    uint32_t const t_start = millis();
    for (int i = 0; !got && (i < LDFU_START_TRIES || millis() - t_start < LDFU_START_PATIENCE_MS); i++)
    {
      if (cancelled()) return done(false, "cancelled");
      got = request(T_START, st, st_len, LDFU_START_WAIT_MS, &a);
    }
    if (!got) return done(false, "no answer to START");
    if (proto < 2 || a.status != ST_BAD_TOKEN || !a.has_nonce || !memcmp(a.nonce, nonce, LDFU_NONCE_LEN)) break;
    memcpy(nonce, a.nonce, LDFU_NONCE_LEN);
    sign_start(st, st_len - LDFU_MAC_LEN, p.token, nonce);
  }
  s_session = a.session;

  if (a.status == ST_BUSY_ERASE)
  {
    emit("{\"ev\":\"progress\",\"stage\":\"erase\",\"hold_ms\":%lu,\"total\":%lu}",
         (unsigned long) a.hold_ms, (unsigned long) total);
    display::session_progress("erase", 0, total, a.rssi, a.rssi_remote, a.hold_ms);
    if (!idle(a.hold_ms + 1000)) return abort_session("cancelled");
    s_last_ack = millis();
    if (!poll_ack(&a)) return done(false, cancelled() ? "cancelled" : "no answer after the erase");
  }
  if (a.status != ST_OK) return done(false, status_name(a.status));

  uint32_t base = a.base;
  uint32_t bitmap = a.bitmap;
  for (;;)
  {
    // Windows: the missing chunks from `base` on, the last one asks for an ACK.
    while (base < total)
    {
      if (cancelled()) return abort_session("cancelled");

      uint32_t ks[LDFU_WINDOW_MAX];
      size_t n = 0;
      for (uint32_t k = base; k < total && k <= base + LDFU_WINDOW_MAX && n < LDFU_WINDOW; k++)
        if (k == base || !((bitmap >> (k - base - 1)) & 1u)) ks[n++] = k;

      lbt();
      for (size_t i = 0; i < n; i++)
      {
        uint8_t chunk[LDFU_CHUNK_LEN];
        uint32_t const off = ks[i] * LDFU_CHUNK_LEN;
        size_t const len = min((uint32_t) LDFU_CHUNK_LEN, info.size - off);
        if (store::read_bin(p.slot, off, chunk, len) != len) return abort_session("cannot read the stored firmware");
        send_frame(i + 1 == n ? T_DATA_ACKREQ : T_DATA, (uint16_t) ks[i], chunk, len);
      }

      if (!wait_ack((uint16_t) ks[n - 1], LDFU_ACK_WAIT_MS, &a) && !poll_ack(&a))
      {
        if (cancelled()) return abort_session("cancelled");
        return done(false, "repeater lost (no acknowledgement for 60 s)");
      }
      if (a.status != ST_OK) return abort_session(status_name(a.status));
      base = a.base;
      bitmap = a.bitmap;
      if (a.hold_ms) idle(a.hold_ms);
      progress("data", base, total, &a);
    }

    progress("finish", base, total, &a);
    got = false;
    for (int i = 0; i < 3 && !got; i++) got = request(T_FINISH, nullptr, 0, LDFU_FINISH_WAIT_MS, &a);
    if (!got) return finish_unanswered();
    if (a.status == ST_OK) return done(true, "image accepted, the application starts");
    if (a.status != ST_INCOMPLETE) return abort_session(status_name(a.status));
    base = a.base;       // INCOMPLETE: send what is still missing
    bitmap = a.bitmap;
  }
}
