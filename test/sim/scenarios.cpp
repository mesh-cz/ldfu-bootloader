// LDFU simulator: the scenarios. MIT License, see LICENSE.
//
// Each scenario builds a new world (a repeater with an application, an
// updater with firmware), plays one situation and checks the outcome in the
// repeater flash, not only in what the updater reports.
//
//   ldfu_sim            all scenarios
//   ldfu_sim -v NAME    one scenario (part of the name), with the event log
//
// The same scenarios run in both builds: ldfu_sim (this bootloader, protocol
// v2) and ldfu_sim_v1 (bootloader 1.0.1, protocol v1); a few are for one
// protocol only, or expect the known weakness of v1.
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "sim_bl.h"
#include "upd_env.h"
#include "world.h"
#include "stub/dfu_types.h"
#include "stub/sim_hw.h"
#include "../../lib/sdk11/components/libraries/bootloader_dfu/bootloader_types.h"
#include "../../src/ldfu/ldfu_params.h"
#include "../../src/ldfu/ldfu_sha256.h"
#include "updater/scan.h"

namespace
{
  const uint8_t TOKEN[8]   = { 0x3A, 0x91, 0x5C, 0x07, 0xE2, 0x44, 0xB8, 0x1F };
  const uint8_t WRONG[8]   = { 0x3A, 0x91, 0x5C, 0x07, 0xE2, 0x44, 0xB8, 0x20 };
  const uint8_t NO_TOKEN[8] = { 0 };
  const uint32_t FREQ      = 869525000u;
  const uint32_t FREQ_ALT  = 869618000u;

  bool        s_verbose;
  int         s_checks_failed;
  std::string s_current;

  void check(bool cond, const char *what)
  {
    if (cond) return;
    s_checks_failed++;
    printf("    FAIL: %s\n", what);
  }

  std::vector<uint8_t> random_bytes(size_t n, uint32_t seed)
  {
    std::vector<uint8_t> v(n);
    uint32_t x = seed * 2654435761u + 1u;
    for (auto &b : v)
    {
      x ^= x << 13; x ^= x >> 17; x ^= x << 5;
      b = (uint8_t) x;
    }
    return v;
  }

  void put32(std::vector<uint8_t> &v, size_t off, uint32_t w)
  {
    for (int i = 0; i < 4; i++) v[off + i] = (uint8_t)(w >> (8 * i));
  }

  // Nordic init packet as adafruit-nrfutil makes it: device type 0x0052, any
  // revision, any application version, SoftDevice "any", CRC16 of the image.
  std::vector<uint8_t> init_packet(const std::vector<uint8_t> &img)
  {
    uint16_t const crc = crc16_compute(img.data(), (uint32_t) img.size(), nullptr);
    return { 0x52, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x00, 0xFE, 0xFF,
             (uint8_t) crc, (uint8_t)(crc >> 8) };
  }

  upd::Firmware app_fw(size_t size, uint32_t seed)
  {
    upd::Firmware fw;
    fw.bin = random_bytes(size, seed);
    put32(fw.bin, 0, 0x20040000u);                       // initial stack pointer
    put32(fw.bin, 4, DFU_BANK_0_REGION_START + 0x1F1u);  // reset handler
    fw.dat  = init_packet(fw.bin);
    fw.name = "app-" + std::to_string(seed) + ".zip";
    return fw;
  }

  upd::Firmware bl_fw(size_t size, uint32_t seed, int board)
  {
    upd::Firmware fw;
    fw.bin = random_bytes(size, seed);
    put32(fw.bin, 0, 0x20040000u);
    put32(fw.bin, 4, BOOTLOADER_REGION_START + 0x2A1u);
    std::string const tag = "LDFU board " + std::to_string(board) + ";";
    memcpy(&fw.bin[size / 2], tag.data(), tag.size());
    fw.dat        = init_packet(fw.bin);
    fw.bootloader = true;
    fw.name       = "ldfu-bootloader-" + std::to_string(board) + ".zip";
    return fw;
  }

  // The repeater as the bench has it: LDFU bootloader, a valid application.
  void repeater_with_app(const upd::Firmware &app)
  {
    world::flash_write(DFU_BANK_0_REGION_START, app.bin.data(), app.bin.size());
    bootloader_settings_t s;
    memset(&s, 0xFF, sizeof(s));
    s.bank_0      = BANK_VALID_APP;
    s.bank_0_crc  = crc16_compute(app.bin.data(), (uint32_t) app.bin.size(), nullptr);
    s.bank_0_size = (uint32_t) app.bin.size();
    s.bank_1      = BANK_INVALID_APP;
    s.sd_image_size = s.bl_image_size = s.app_image_size = s.sd_image_start = 0;
    world::flash_write(BOOTLOADER_SETTINGS_ADDRESS, &s, sizeof(s));
    std::vector<uint8_t> const old_bl = random_bytes(30000, 99);
    world::flash_write(BOOTLOADER_REGION_START, old_bl.data(), old_bl.size());
  }

  bool flash_equals(uint32_t addr, const std::vector<uint8_t> &img)
  {
    std::vector<uint8_t> v(img.size());
    world::flash_read(addr, v.data(), v.size());
    return v == img;
  }

  bool flash_blank(uint32_t addr, size_t len)
  {
    for (size_t i = 0; i < len; i += 4)
      if (world::flash_word(addr + (uint32_t) i) != 0xFFFFFFFFu) return false;
    return true;
  }

  unsigned data_frames()
  {
    return world::stats().frames[world::FROM_UPD][0x12] + world::stats().frames[world::FROM_UPD][0x13];
  }

  unsigned chunks_of(const upd::Firmware &fw)
  {
    return (unsigned)((fw.bin.size() + 239) / 240);
  }

  void begin(uint32_t seed)
  {
    world::reset(seed);
    upd::reset();
  }

  // The repeater runs its application; the admin sends `start ldfu ota`.
  void start_ota(const upd::Firmware &old_app, uint32_t freq = FREQ, bool power_cycle = false)
  {
    repeater_with_app(old_app);
    world::power_on();
    world::advance_ms(1000);
    world::app_start_ldfu_ota(TOKEN, freq, power_cycle);
    world::advance_ms(power_cycle ? 1500 : 200);
  }

  void note(const upd::Result &r)
  {
    printf("    session: %s, \"%s\", %u s\n", r.ok ? "ok" : "failed", r.msg.c_str(), r.secs);
  }

  //------------------------------------------------------------------+
  // Scenarios
  //------------------------------------------------------------------+
  void sc_normal()
  {
    begin(1);
    upd::Firmware const old_app = app_fw(200000, 1), app = app_fw(300000, 2);
    start_ota(old_app);
    int const slot = upd::add_firmware(app);
    upd::Result const r = upd::run(slot, TOKEN);
    note(r);
    world::advance_ms(2000);
    check(r.ok, "the session reports success");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
    check(bootloader_app_is_valid(), "the application is valid");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
    check(!sim_bl_record_present(), "the token record is gone");
    check(data_frames() == chunks_of(app), "no chunk sent twice");
    check(world::stats().fatal == 0, "no chip reset by error");
  }

  void sc_loss(double loss, uint32_t seed)
  {
    begin(seed);
    upd::Firmware const old_app = app_fw(150000, 3), app = app_fw(250000, 4);
    start_ota(old_app);
    world::link().loss_up = loss;
    world::link().loss_down = loss;
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    printf("    DATA frames %u for %u chunks, lost %u/%u\n", data_frames(), chunks_of(app),
           world::stats().lost[world::FROM_UPD], world::stats().lost[world::FROM_BL]);
    world::advance_ms(15000);
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
    check(world::stats().fatal == 0, "no chip reset by error");
    check(r.ok, "the session reports success");
  }

  void sc_loss10() { sc_loss(0.10, 10); }
  void sc_loss30() { sc_loss(0.30, 30); }

  void sc_outage_short()
  {
    begin(5);
    upd::Firmware const old_app = app_fw(150000, 5), app = app_fw(250000, 6);
    start_ota(old_app);
    uint32_t const t = world::now_ms();
    world::add_outage(t + 40000, t + 70000);   // 30 s gone, within the 60 s session timeout
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    world::advance_ms(2000);
    check(r.ok, "the session survives a 30 s outage");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_outage_resume()
  {
    begin(6);
    upd::Firmware const old_app = app_fw(150000, 7), app = app_fw(300000, 8);
    start_ota(old_app);
    uint32_t const t = world::now_ms();
    world::add_outage(t + 40000, t + 200000);   // the updater gives up, the repeater suspends
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, TOKEN);
    note(r1);
    check(!r1.ok, "the first session fails (out of range)");
    unsigned const sent1 = data_frames();
    world::advance_to((uint64_t)(t + 200000) * 1000u);
    upd::Beacon const b = upd::wait_beacon(15000);
    check(b.heard && (b.flags & 0x04), "the repeater beacons a suspended session");
    check(b.susp_next > 0, "the suspended session has chunks stored");
    upd::Result const r2 = upd::run(slot, TOKEN);
    note(r2);
    printf("    DATA frames %u (first session %u) for %u chunks, resumed at %u\n", data_frames(), sent1,
           chunks_of(app), b.susp_next);
    world::advance_ms(2000);
    check(r2.ok, "the resumed session succeeds");
    check(data_frames() - sent1 <= chunks_of(app) - b.susp_next + 64, "the resume sends only what is missing");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_bad_token()
  {
    begin(7);
    upd::Firmware const old_app = app_fw(150000, 9), app = app_fw(200000, 10);
    start_ota(old_app);
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, WRONG);
    note(r1);
    check(!r1.ok && r1.msg == "BAD_TOKEN", "a wrong token gets BAD_TOKEN");
    check(flash_equals(DFU_BANK_0_REGION_START, old_app.bin), "the old application is untouched");
    check(bootloader_app_is_valid(), "the old application is still valid");
    upd::Result const r2 = upd::run(slot, TOKEN);
    note(r2);
    world::advance_ms(2000);
    check(r2.ok, "the right token works afterwards");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
  }

  void sc_no_app_no_token()
  {
    begin(8);
    // Blank repeater (application erased, no token record): no token needed.
    world::power_on();
    world::advance_ms(500);
    check(sim_bl_mode == SIM_BL_DFU && !sim_bl_token_required(), "radio DFU without a token");
    upd::Firmware const app = app_fw(120000, 11);
    upd::Result const r = upd::run(upd::add_firmware(app), NO_TOKEN);
    note(r);
    world::advance_ms(2000);
    check(r.ok, "the session succeeds");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_power_cut_erase()
  {
    begin(9);
    upd::Firmware const old_app = app_fw(200000, 12), app = app_fw(250000, 13);
    start_ota(old_app, FREQ_ALT);
    world::upd_set_freq(FREQ_ALT);
    int erases = 0;
    world::power_cut_on_flash([&](int op, uint32_t addr) {
      return op == 0 && addr >= DFU_BANK_0_REGION_START && addr < BOOTLOADER_REGION_START && ++erases == 20;
    }, 3000);
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, TOKEN);
    note(r1);
    check(!r1.ok, "the first session fails");
    check(world::stats().power_cuts == 1, "the power was cut during the erase");
    world::advance_ms(5000);
    check(sim_bl_mode == SIM_BL_DFU, "after the cut: radio DFU (the application is gone)");
    check(sim_bl_token_required(), "the token record still asks for the token");
    check(sim_bl_freq_hz() == FREQ_ALT, "the token record keeps the frequency");
    upd::Result const r2 = upd::run(slot, TOKEN);
    note(r2);
    world::advance_ms(2000);
    check(r2.ok, "a new session succeeds");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_power_cut_write()
  {
    begin(10);
    upd::Firmware const old_app = app_fw(200000, 14), app = app_fw(300000, 15);
    start_ota(old_app);
    world::power_cut_on_flash([&](int op, uint32_t addr) {
      return op == 1 && addr == DFU_BANK_0_REGION_START + 150000u;
    }, 2000);
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, TOKEN);
    note(r1);
    check(!r1.ok, "the first session fails");
    world::advance_ms(5000);
    check(sim_bl_mode == SIM_BL_DFU && sim_bl_token_required(), "radio DFU with the token after the cut");
    upd::Result const r2 = upd::run(slot, TOKEN);
    note(r2);
    world::advance_ms(2000);
    check(r2.ok, "a new session succeeds");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
  }

  void sc_request_power_on()
  {
    begin(11);
    // `start ldfu ota`, then a power-on reset: RAM and GPREGRET are lost, the
    // request slot in flash brings the bootloader into radio DFU anyway.
    upd::Firmware const old_app = app_fw(150000, 16), app = app_fw(150000, 17);
    start_ota(old_app, FREQ, true);
    check(sim_bl_mode == SIM_BL_DFU && sim_bl_token_required(), "radio DFU from the flash request");
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    world::advance_ms(2000);
    check(r.ok, "the session succeeds");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_request_slots_full()
  {
    begin(12);
    upd::Firmware const old_app = app_fw(150000, 18);
    repeater_with_app(old_app);
    // 32 slots taken by earlier requests (magic 0)
    for (uint32_t i = 0; i < LDFU_REQUEST_SLOTS; i++)
    {
      uint32_t const z[5] = { 0, 869525000u, 0, 0, 0 };
      world::flash_write(BOOTLOADER_SETTINGS_ADDRESS + LDFU_REQUEST_OFFSET + i * LDFU_REQUEST_SLOT, z, sizeof(z));
    }
    world::power_on();
    world::advance_ms(1000);
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
    check(flash_blank(BOOTLOADER_SETTINGS_ADDRESS + LDFU_REQUEST_OFFSET, 0x400), "the full request area was compacted");
    check(bootloader_app_is_valid(), "the settings survived the compaction");
    world::app_start_ldfu_ota(TOKEN, FREQ, true);
    world::advance_ms(1500);
    check(sim_bl_mode == SIM_BL_DFU && sim_bl_token_required(), "a new request works after it");
  }

  void sc_idle_timeout()
  {
    begin(13);
    upd::Firmware const old_app = app_fw(150000, 19);
    start_ota(old_app);
    check(sim_bl_mode == SIM_BL_DFU, "radio DFU after start ldfu ota");
    world::advance_ms(9 * 60 * 1000);
    check(sim_bl_mode == SIM_BL_DFU, "still waiting after 9 min");
    world::advance_ms(2 * 60 * 1000);
    check(sim_bl_mode == SIM_BL_APP, "back in the application after 10 min");
    check(flash_equals(DFU_BANK_0_REGION_START, old_app.bin), "the application is untouched");
  }

  void sc_finish_ack_lost()
  {
    begin(14);
    upd::Firmware const old_app = app_fw(150000, 20), app = app_fw(150000, 21);
    start_ota(old_app);
    // Lose every ACK with status OK that answers a FINISH (seq >= 0xF000).
    world::set_drop_filter([](int src, const uint8_t *f, size_t n) {
      return src == world::FROM_BL && n >= 24 && f[0] == 0x20 && f[8] == 0 && (f[6] | (f[7] << 8)) >= 0xF000 &&
             sim_bl_base() * 240u >= 150000u;
    });
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    world::advance_ms(2000);
    check(r.ok, "the updater concludes success from the silence");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
  }

  void sc_bad_crc()
  {
    begin(15);
    upd::Firmware const old_app = app_fw(150000, 22);
    upd::Firmware app = app_fw(150000, 23);
    start_ota(old_app);
    upd::Firmware bad = app;
    bad.crc_override = 0x12345678u;
    upd::Result const r1 = upd::run(upd::add_firmware(bad), TOKEN);
    note(r1);
    check(!r1.ok && r1.msg == "BAD_CRC", "a wrong CRC32 gets BAD_CRC");
    check(!bootloader_app_is_valid(), "nothing invalid is started");
    world::advance_ms(3000);
    check(sim_bl_mode == SIM_BL_DFU, "the repeater stays in radio DFU");
    upd::Result const r2 = upd::run(upd::add_firmware(app), TOKEN);
    note(r2);
    world::advance_ms(2000);
    check(r2.ok, "the right image works afterwards");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_bad_image_crc16()
  {
    begin(16);
    upd::Firmware const old_app = app_fw(150000, 24);
    upd::Firmware app = app_fw(150000, 25);
    app.dat[12] ^= 0x55;   // CRC16 in the init packet does not match the image
    start_ota(old_app);
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    check(!r.ok && r.msg == "INVALID_IMAGE", "the DFU core refuses the image");
    check(!bootloader_app_is_valid(), "nothing invalid is started");
  }

  void sc_cancel()
  {
    begin(17);
    upd::Firmware const old_app = app_fw(150000, 26), app = app_fw(250000, 27);
    start_ota(old_app);
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, TOKEN, 15000, 30000);
    note(r1);
    check(!r1.ok && r1.msg == "cancelled", "the user cancels");
    world::advance_ms(1000);
    check(sim_bl_state() == 0, "the repeater ended the session (ABORT)");
    upd::Result const r2 = upd::run(slot, TOKEN);
    note(r2);
    world::advance_ms(2000);
    check(r2.ok, "a new session succeeds");
  }

  void sc_bootloader_update()
  {
    begin(18);
    upd::Firmware const old_app = app_fw(200000, 28);
    upd::Firmware const bl = bl_fw(36000, 29, SIM_BOARD_ID);
    start_ota(old_app);
    upd::Result const r = upd::run(upd::add_firmware(bl), TOKEN);
    note(r);
    world::advance_ms(3000);
    check(r.ok, "the session succeeds");
    check(world::stats().bl_copies == 1, "the MBR copied the bootloader");
    check(flash_equals(BOOTLOADER_REGION_START, bl.bin), "the new bootloader is in place");
    check(flash_blank(sim_bl_stage_addr(), DFU_BL_IMAGE_MAX_SIZE), "the staging area is erased again");
    check(flash_equals(DFU_BANK_0_REGION_START, old_app.bin), "the application is untouched");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_bootloader_wrong_board()
  {
    begin(19);
    upd::Firmware const old_app = app_fw(200000, 30);
    upd::Firmware const bl = bl_fw(36000, 31, SIM_BOARD_ID + 1);
    start_ota(old_app);
    upd::Result const r = upd::run(upd::add_firmware(bl), TOKEN);
    note(r);
    check(!r.ok && r.msg == "INVALID_IMAGE", "a bootloader of another board is refused");
    check(world::stats().bl_copies == 0, "nothing copied");
    check(bootloader_app_is_valid(), "the application is still valid");
  }

  void sc_power_cut_bl_stage()
  {
    begin(20);
    upd::Firmware const old_app = app_fw(200000, 32);
    upd::Firmware const bl = bl_fw(36000, 33, SIM_BOARD_ID);
    start_ota(old_app);
    world::power_cut_on_flash([](int op, uint32_t addr) {
      return op == 1 && addr == sim_bl_stage_addr() + 20000u;
    }, 2000);
    int const slot = upd::add_firmware(bl);
    upd::Result const r = upd::run(slot, TOKEN);
    note(r);
    world::advance_ms(5000);
    check(!r.ok, "the session fails");
    check(sim_bl_mode == SIM_BL_APP, "the application still starts (a bootloader update keeps it)");
    check(world::stats().bl_copies == 0, "nothing copied");
  }


  //------------------------------------------------------------------+
  // Protocol v2 (bootloader 1.1.0) and what v1 lets through
  //------------------------------------------------------------------+
  bool v2() { return sim_bl_protocol() >= 2; }

  // Sends a raw frame from the updater's radio and waits for the ACK that
  // echoes its seq. Returns the status, -1 without an answer.
  int raw_exchange(const std::vector<uint8_t> &frame, uint32_t wait_ms = 1500)
  {
    world::upd_send(frame.data(), frame.size());
    uint16_t const seq = (uint16_t)(frame[6] | (frame[7] << 8));
    uint32_t const t0 = world::now_ms();
    uint8_t f[255];
    int8_t rssi;
    while (world::now_ms() - t0 < wait_ms)
    {
      int const n = world::upd_poll(f, sizeof(f), &rssi);
      if (n >= 24 && f[0] == 0x20 && memcmp(&f[2], &frame[2], 4) == 0 && (f[22] | (f[23] << 8)) == seq) return f[8];
      world::advance_ms(1);
    }
    return -1;
  }

  // Changes chunk k of img (attacker data) and then 8 bytes at its end so that
  // the CRC32 of the whole image and the CRC16 of the init packet stay the
  // same: both are affine over GF(2), 48 equations in 64 unknown bits.
  std::vector<uint8_t> forge_same_crcs(const std::vector<uint8_t> &img, uint32_t k)
  {
    auto G = [](const std::vector<uint8_t> &v) {
      return ((uint64_t) upd::crc32(v) << 16) | crc16_compute(v.data(), (uint32_t) v.size(), nullptr);
    };
    uint64_t const target = G(img);
    size_t const off = (size_t) k * 240u, win = off + 232;   // the last 8 bytes of the chunk
    std::vector<uint8_t> f = img;
    for (size_t i = off; i < win; i++) f[i] ^= 0x5A;          // the attacker's bytes
    uint64_t const base = G(f);
    uint64_t col[64];
    for (int b = 0; b < 64; b++)
    {
      f[win + b / 8] ^= (uint8_t)(1u << (b % 8));
      col[b] = G(f) ^ base;
      f[win + b / 8] ^= (uint8_t)(1u << (b % 8));
    }
    // Row r: output bit r; coefficients of the 64 unknowns, right-hand side.
    uint64_t coef[48], rhs[48];
    for (int r = 0; r < 48; r++)
    {
      coef[r] = 0;
      rhs[r]  = ((target ^ base) >> r) & 1u;
      for (int b = 0; b < 64; b++) coef[r] |= ((col[b] >> r) & 1u) << b;
    }
    int pivot[48];
    int rank = 0;
    for (int b = 0; b < 64 && rank < 48; b++)
    {
      int p = rank;
      while (p < 48 && !((coef[p] >> b) & 1u)) p++;
      if (p == 48) continue;
      std::swap(coef[rank], coef[p]);
      std::swap(rhs[rank], rhs[p]);
      for (int r = 0; r < 48; r++)
        if (r != rank && ((coef[r] >> b) & 1u)) { coef[r] ^= coef[rank]; rhs[r] ^= rhs[rank]; }
      pivot[rank++] = b;
    }
    for (int r = rank; r < 48; r++)
      if (rhs[r]) return {};                                   // no solution
    for (int r = 0; r < rank; r++)
      if (rhs[r]) f[win + pivot[r] / 8] ^= (uint8_t)(1u << (pivot[r] % 8));   // free unknowns stay 0
    return G(f) == target ? f : std::vector<uint8_t>();
  }

  void sc_forged_chunk()
  {
    begin(21);
    upd::Firmware const old_app = app_fw(150000, 34), app = app_fw(100000, 35);
    uint32_t const K = 50;
    std::vector<uint8_t> const forged = forge_same_crcs(app.bin, K);
    check(!forged.empty(), "a forgery with the same CRC32 and CRC16 exists");
    if (forged.empty()) return;
    start_ota(old_app);
    // Someone on the air replaces chunk K the first time it is sent (same
    // session id, same seq: DATA frames carry no proof).
    bool done = false;
    world::set_tamper([&](int src, std::vector<uint8_t> &f) {
      if (src == world::FROM_UPD && !done && f.size() == 8 + 240 && (f[0] == 0x12 || f[0] == 0x13) &&
          (f[6] | (f[7] << 8)) == K)
      {
        memcpy(&f[8], &forged[K * 240u], 240);
        done = true;
      }
    });
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, TOKEN);
    note(r1);
    world::set_tamper(nullptr);
    check(done, "the chunk was replaced on the air");
    if (v2())
    {
      check(!r1.ok && r1.msg == "BAD_CRC", "v2: the SHA-256 of START catches the forged chunk (BAD_CRC)");
      check(!bootloader_app_is_valid(), "v2: the forged image is never started");
      world::advance_ms(3000);
      check(sim_bl_mode == SIM_BL_DFU, "v2: the repeater stays in radio DFU");
      upd::Result const r2 = upd::run(slot, TOKEN);
      note(r2);
      world::advance_ms(2000);
      check(r2.ok, "v2: the right image works afterwards");
      check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "v2: the new application is in flash");
    }
    else
    {
      // Known weakness of v1 (the reason for v2): CRC32 and CRC16 can be forged.
      world::advance_ms(2000);
      check(r1.ok, "v1 (known weakness): the forged image is accepted");
      check(flash_equals(DFU_BANK_0_REGION_START, forged), "v1 (known weakness): the forged image is in flash");
    }
  }

  void sc_replay_start()
  {
    begin(22);
    upd::Firmware const old_app = app_fw(200000, 36), app = app_fw(250000, 37);
    start_ota(old_app);
    // An eavesdropper records the START of the session.
    std::vector<uint8_t> recorded;
    world::set_tamper([&](int src, std::vector<uint8_t> &f) {
      if (src == world::FROM_UPD && f[0] == 0x10 && recorded.empty()) recorded = f;
    });
    world::power_cut_on_flash([](int op, uint32_t addr) {
      return op == 1 && addr == DFU_BANK_0_REGION_START + 120000u;
    }, 2000);
    int const slot = upd::add_firmware(app);
    upd::Result const r1 = upd::run(slot, TOKEN);
    note(r1);
    world::set_tamper(nullptr);
    check(!r1.ok && !recorded.empty(), "the first session is cut off, its START recorded");
    world::advance_ms(5000);
    check(sim_bl_mode == SIM_BL_DFU && sim_bl_token_required(), "radio DFU with the same token (record)");

    // Replayed later: the token record keeps the same token.
    int erases = 0;
    world::power_cut_on_flash([&](int op, uint32_t addr) {
      if (op == 0 && addr >= DFU_BANK_0_REGION_START && addr < BOOTLOADER_REGION_START) erases++;
      return false;
    }, 0);
    int const st = raw_exchange(recorded);
    printf("    replayed START: status %d, %d pages erased\n", st, erases);
    if (v2())
    {
      check(st == 2, "v2: the replayed START gets BAD_TOKEN (the nonce changed)");
      check(erases == 0 && sim_bl_state() == 0, "v2: nothing erased, no session");
    }
    else
    {
      check(st == 1, "v1 (known weakness): the replayed START is accepted (BUSY_ERASE)");
    }
    world::advance_ms(65000);   // v1: the replayed session first times out (suspended)
    upd::Result const r2 = upd::run(slot, TOKEN);
    note(r2);
    world::advance_ms(2000);
    check(r2.ok, "the right updater works afterwards");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
  }

  void sc_start_ack_lost()
  {
    begin(23);
    upd::Firmware const old_app = app_fw(200000, 38), app = app_fw(400000, 39);
    start_ota(old_app);
    // The BUSY_ERASE answer is lost: the repeater erases ~9 s and does not
    // listen meanwhile; the updater must keep asking.
    bool dropped = false;
    world::set_drop_filter([&](int src, const uint8_t *f, size_t n) {
      if (src == world::FROM_BL && !dropped && n >= 24 && f[0] == 0x20 && f[8] == 1) return dropped = true;
      return false;
    });
    std::map<uint32_t, int> erased;
    world::power_cut_on_flash([&](int op, uint32_t addr) {
      if (op == 0) erased[addr]++;
      return false;
    }, 0);
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    world::advance_ms(2000);
    bool twice = false;
    for (auto const &e : erased) twice |= e.second > 1 && e.first < BOOTLOADER_SETTINGS_ADDRESS;
    check(dropped, "the BUSY_ERASE answer was lost");
    check(r.ok, "the session succeeds");
    check(!twice, "no page erased twice (the repeated START keeps the session)");
    check(flash_equals(DFU_BANK_0_REGION_START, app.bin), "the new application is in flash");
  }

  void sc_stale_nonce()
  {
    begin(24);
    upd::Firmware const old_app = app_fw(150000, 40), app = app_fw(150000, 41);
    start_ota(old_app);
    // The updater missed the latest beacon: its nonce is used up.
    upd::before_session([] {
      scan::Repeater *r = const_cast<scan::Repeater *>(scan::find(sim_bl_target_id()));
      if (r) r->nonce[0] ^= 0xFF;
    });
    upd::Result const r = upd::run(upd::add_firmware(app), TOKEN);
    note(r);
    world::advance_ms(2000);
    check(r.ok, "the session succeeds with the nonce of the BAD_TOKEN answer");
    check(world::stats().frames[world::FROM_UPD][0x10] == 2, "two STARTs: the stale one and the new one");
    check(sim_bl_mode == SIM_BL_APP, "the application runs");
  }

  void sc_old_updater()
  {
    begin(25);
    upd::Firmware const old_app = app_fw(150000, 42), app = app_fw(150000, 43);
    start_ota(old_app);
    upd::Beacon const b = upd::wait_beacon(15000);
    check(b.heard, "beacon heard");
    // START of updater 1.0.x: version 1, the token in clear.
    std::vector<uint8_t> f(8 + 20 + app.dat.size());
    f[0] = 0x10;
    put32(f, 2, b.id);
    f[6] = 0x00; f[7] = 0xF0;
    f[8] = 1;
    memcpy(&f[10], TOKEN, 8);
    f[18] = 0x04;
    put32(f, 19, (uint32_t) app.bin.size());
    put32(f, 23, upd::crc32(app.bin));
    f[27] = (uint8_t) app.dat.size();
    memcpy(&f[28], app.dat.data(), app.dat.size());
    int const st = raw_exchange(f);
    check(st == 4, "a v1 START gets BAD_PARAM (the token is never taken in clear)");
    check(bootloader_app_is_valid() && flash_equals(DFU_BANK_0_REGION_START, old_app.bin), "the application is untouched");
  }

  std::string hex(const uint8_t *p, size_t n)
  {
    std::string s;
    char b[3];
    for (size_t i = 0; i < n; i++) { snprintf(b, sizeof(b), "%02x", p[i]); s += b; }
    return s;
  }

  void sc_sha_vectors()
  {
    begin(26);
    uint8_t h[32];
    ldfu_sha256_t c;
    auto sha = [&](const std::string &m) {
      ldfu_sha256_init(&c);
      ldfu_sha256_update(&c, m.data(), (uint32_t) m.size());
      ldfu_sha256_final(&c, h);
      return hex(h, 32);
    };
    check(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
    check(sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 abc");
    check(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "SHA-256 two blocks");
    ldfu_sha256_init(&c);
    std::string const a(1000, 'a');
    for (int i = 0; i < 1000; i++) ldfu_sha256_update(&c, a.data(), 1000);
    ldfu_sha256_final(&c, h);
    check(hex(h, 32) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "SHA-256 of a million a");
    // RFC 4231 test cases 1 and 2
    uint8_t key1[20];
    memset(key1, 0x0b, sizeof(key1));
    ldfu_hmac_sha256(key1, 20, "Hi There", 8, h);
    check(hex(h, 32) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "HMAC-SHA256 RFC 4231 case 1");
    ldfu_hmac_sha256((const uint8_t *) "Jefe", 4, "what do ya want for nothing?", 28, h);
    check(hex(h, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "HMAC-SHA256 RFC 4231 case 2");
  }

  struct Scenario
  {
    const char *name;
    void (*fn)();
    int         proto;       // 0 (omitted): both builds; 1 or 2: only against that protocol
  };

  const Scenario SCENARIOS[] = {
    { "normal",            sc_normal },
    { "loss10",            sc_loss10 },
    { "loss30",            sc_loss30 },
    { "outage-short",      sc_outage_short },
    { "outage-resume",     sc_outage_resume },
    { "bad-token",         sc_bad_token },
    { "no-app-no-token",   sc_no_app_no_token },
    { "power-cut-erase",   sc_power_cut_erase },
    { "power-cut-write",   sc_power_cut_write },
    { "request-power-on",  sc_request_power_on },
    { "request-slots-full", sc_request_slots_full },
    { "idle-timeout",      sc_idle_timeout },
    { "finish-ack-lost",   sc_finish_ack_lost },
    { "bad-crc32",         sc_bad_crc, 1 },   // v2 checks the SHA-256 instead: forged-chunk
    { "bad-crc16",         sc_bad_image_crc16 },
    { "cancel",            sc_cancel },
    { "bl-update",         sc_bootloader_update },
    { "bl-wrong-board",    sc_bootloader_wrong_board },
    { "bl-power-cut",      sc_power_cut_bl_stage },
    { "start-ack-lost",    sc_start_ack_lost },
    { "forged-chunk",      sc_forged_chunk },
    { "replay-start",      sc_replay_start },
    { "stale-nonce",       sc_stale_nonce, 2 },
    { "old-updater",       sc_old_updater, 2 },
    { "sha256-vectors",    sc_sha_vectors },
  };
}

int main(int argc, char **argv)
{
  const char *only = nullptr;
  for (int i = 1; i < argc; i++)
  {
    if (strcmp(argv[i], "-v") == 0) s_verbose = true;
    else only = argv[i];
  }

  printf("LDFU simulator: bootloader protocol v%d%s\n\n", sim_bl_protocol(),
         sim_bl_protocol() < 2 ? " (transport of release 1.0.1)" : "");
  int failed = 0, run = 0;
  for (auto const &sc : SCENARIOS)
  {
    if (only && !strstr(sc.name, only)) continue;
    if (sc.proto && sc.proto != sim_bl_protocol()) continue;
    run++;
    s_current = sc.name;
    s_checks_failed = 0;
    printf("%s\n", sc.name);
    sc.fn();
    if (s_verbose || s_checks_failed)
    {
      for (auto const &l : world::log()) printf("    | %s\n", l.c_str());
    }
    if (s_verbose)
    {
      for (auto const &e : upd::events())
        if (e.find("\"done\"") != std::string::npos || e.find("\"erase\"") != std::string::npos)
          printf("    > %s\n", e.c_str());
    }
    printf("  %s (virtual %.1f s)\n", s_checks_failed ? "FAILED" : "ok", world::now_us() / 1e6);
    if (s_checks_failed) failed++;
  }
  printf("\n%d of %d scenarios passed\n", run - failed, run);
  return failed ? 1 : 0;
}
