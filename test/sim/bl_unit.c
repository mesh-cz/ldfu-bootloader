/*
 * LDFU simulator: the repeater side. MIT License, see LICENSE.
 *
 * One translation unit with the real radio DFU code of this repository:
 * src/ldfu/ldfu_transport.c (with SIM_BL_V1: the frozen transport of release
 * 1.0.1, v1/), the SDK11 DFU core (dfu_single_bank.c), the init
 * packet check (dfu_init.c) and the flash page cache (flash_nrf5x.c). Only the
 * hardware is simulated: flash, RAM, radio, timers (stub/ and world.cpp).
 *
 * Also here, as small copies: the parts of main.c and bootloader.c that start
 * radio DFU and act on its result. Keep them in step with those files.
 *
 * A reset (power cut, chip reset) must bring every static back to its start
 * value: bl_reset_statics() lists them. A new static in one of the included
 * files belongs there too.
 */
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "sim_hw.h"
#include "nrf.h"
#include "app_timer.h"
#include "pstorage.h"

// pstorage_raw.c
uint8_t  *dfu_page_erased;
uint32_t  dfu_image_page_count;
uint32_t  dfu_base_address;

uint32_t pstorage_init(void) { return 0; }
uint32_t pstorage_register(pstorage_module_param_t *p, pstorage_handle_t *h) { (void) p; (void) h; return 0; }
uint32_t pstorage_clear(pstorage_handle_t *h, uint32_t size)
{
  (void) h; (void) size;
  sim_fatal("pstorage_clear (BLE OTA path) called", 0, __FILE__, __LINE__);
  return 1;
}
uint32_t pstorage_store(pstorage_handle_t *h, uint8_t *src, uint32_t size, uint32_t off)
{
  (void) h; (void) src; (void) size; (void) off;
  sim_fatal("pstorage_store (BLE OTA path) called", 0, __FILE__, __LINE__);
  return 1;
}

// main.c: radio DFU writes through the NVMC
bool is_ota(void) { return false; }

//--------------------------------------------------------------------+
// app_timer on the bootloader clock
//--------------------------------------------------------------------+
extern uint64_t sim_bl_now;   // world.cpp, microseconds

#define SIM_TIMERS 4
static sim_timer_t *s_timers[SIM_TIMERS];
static int s_n_timers;

uint32_t app_timer_create(app_timer_id_t const *p_id, app_timer_mode_t mode, app_timer_timeout_handler_t handler)
{
  sim_timer_t *t = *p_id;
  t->handler = handler;
  t->mode    = mode;
  t->running = false;
  for (int i = 0; i < s_n_timers; i++)
    if (s_timers[i] == t) return 0;
  if (s_n_timers < SIM_TIMERS) s_timers[s_n_timers++] = t;
  return 0;
}

uint32_t app_timer_start(app_timer_id_t t, uint32_t ticks, void *ctx)
{
  (void) ctx;
  t->running   = true;
  t->period_ms = ticks;
  t->next_us   = sim_bl_now + (uint64_t) ticks * 1000u;
  return 0;
}

uint32_t app_timer_stop(app_timer_id_t t)
{
  t->running = false;
  return 0;
}

static void timers_run(void)
{
  for (int i = 0; i < s_n_timers; i++)
  {
    sim_timer_t *t = s_timers[i];
    while (t->running && t->next_us <= sim_bl_now)
    {
      if (t->mode == APP_TIMER_MODE_REPEATED) t->next_us += (uint64_t) t->period_ms * 1000u;
      else t->running = false;
      t->handler(NULL);
    }
  }
}

//--------------------------------------------------------------------+
// Radio (ldfu_radio.h) and MCU port (ldfu_radio_port.h)
//--------------------------------------------------------------------+
#include "ldfu_radio.h"
#include "ldfu_radio_port.h"

uint32_t sim_bl_freq;

bool ldfu_radio_freq_valid(uint32_t hz)   // as src/ldfu/ldfu_radio.c
{
  return (hz >= 430000000u && hz <= 440000000u) ||
         (hz >= 863000000u && hz <= 870000000u) ||
         (hz >= 902000000u && hz <= 928000000u);
}

int ldfu_radio_init(uint32_t freq_hz, int8_t tx_power_dbm)
{
  (void) tx_power_dbm;
  if (!ldfu_radio_freq_valid(freq_hz)) return -1;
  sim_bl_freq = freq_hz;
  return 0;
}

int ldfu_radio_send(const uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  (void) timeout_ms;
  return sim_bl_radio_send(buf, len);
}

int ldfu_radio_rx_start(void)
{
  sim_bl_radio_rx_start();
  return LDFU_RADIO_DONE;
}

int ldfu_radio_rx_poll(uint8_t *buf, size_t cap, size_t *len, int8_t *rssi)
{
  return sim_bl_radio_poll(buf, cap, len, rssi);
}

void ldfu_radio_sleep(void) { sim_bl_radio_sleep(); }
void ldfu_port_delay_ms(uint32_t ms) { sim_bl_spend_us(ms * 1000u); }
void ldfu_port_deinit(void) { }
void ldfu_port_random(uint8_t *out, size_t len) { sim_random(out, len); }

//--------------------------------------------------------------------+
// The code under test
//--------------------------------------------------------------------+
#ifdef SIM_BL_V1
// Compatibility build: the transport of the released bootloader 1.0.1
// (protocol v1) against the current updater.
#include "v1/ldfu_transport_1_0_1.c"
#else
#include "../../src/ldfu/ldfu_transport.c"   // ldfu_sha256.c: own object, the updater uses it too
#endif
#include "../../lib/sdk11/components/libraries/bootloader_dfu/dfu_single_bank.c"
#include "../../src/dfu_init.c"
#include "../../src/flash_nrf5x.c"

//--------------------------------------------------------------------+
// bootloader.c (the parts radio DFU uses)
//--------------------------------------------------------------------+
typedef enum
{
  BOOTLOADER_UPDATING,
  BOOTLOADER_SETTINGS_SAVING,
  BOOTLOADER_COMPLETE,
  BOOTLOADER_TIMEOUT,
  BOOTLOADER_RESET,
} bootloader_status_t;

volatile bool dfu_startup_packet_received;
static bootloader_status_t   m_update_status;
static bootloader_settings_t m_settings __attribute__((aligned(4)));   // static in bootloader_dfu_update_process()

uint16_t crc16_compute(uint8_t const *p_data, uint32_t size, uint16_t const *p_crc);

static void bootloader_util_settings_get(bootloader_settings_t const **pp)
{
  *pp = (bootloader_settings_t const *) BOOTLOADER_SETTINGS_ADDRESS;
}

bool bootloader_app_is_valid(void)
{
  uint32_t const app_addr = DFU_BANK_0_REGION_START;
  bootloader_settings_t const *p;
  bootloader_util_settings_get(&p);

  if (*((uint32_t *) app_addr) == 0xFFFFFFFFu && *((uint32_t *)(app_addr + 4)) == 0xFFFFFFFFu) return false;
  if (p->bank_0 != BANK_VALID_APP) return false;
  uint16_t image_crc = 0;
  if (p->bank_0_crc != 0) image_crc = crc16_compute((uint8_t *) app_addr, p->bank_0_size, NULL);
  return image_crc == p->bank_0_crc;
}

static void bootloader_settings_save(bootloader_settings_t *p)
{
  ldfu_settings_write(p);   // keeps the LDFU token record in the same page
  if (m_update_status == BOOTLOADER_SETTINGS_SAVING) m_update_status = BOOTLOADER_COMPLETE;
}

void bootloader_dfu_update_process(dfu_update_status_t update_status)
{
  bootloader_settings_t const *p;
  bootloader_util_settings_get(&p);

  switch (update_status.status_code)
  {
    case DFU_UPDATE_APP_COMPLETE:
      m_settings.bank_0_crc  = update_status.app_crc;
      m_settings.bank_0_size = update_status.app_size;
      m_settings.bank_0      = BANK_VALID_APP;
      m_settings.bank_1      = BANK_INVALID_APP;
      m_update_status        = BOOTLOADER_SETTINGS_SAVING;
      bootloader_settings_save(&m_settings);
      break;

    case DFU_UPDATE_BOOT_COMPLETE:
      m_settings.bank_0         = p->bank_0;
      m_settings.bank_0_crc     = p->bank_0_crc;
      m_settings.bank_0_size    = p->bank_0_size;
      m_settings.bank_1         = BANK_VALID_BOOT;
      m_settings.sd_image_size  = update_status.sd_size;
      m_settings.bl_image_size  = update_status.bl_size;
      m_settings.app_image_size = update_status.app_size;
      m_settings.sd_image_start = update_status.sd_image_start;
      m_update_status           = BOOTLOADER_SETTINGS_SAVING;
      bootloader_settings_save(&m_settings);
      break;

    case DFU_UPDATE_SD_SWAPPED:
      if (p->bank_0 == BANK_VALID_SD)
      {
        m_settings.bank_0_crc  = 0;
        m_settings.bank_0_size = 0;
        m_settings.bank_0      = BANK_INVALID_APP;
      }
      else
      {
        m_settings.bank_0      = p->bank_0;
        m_settings.bank_0_crc  = p->bank_0_crc;
        m_settings.bank_0_size = p->bank_0_size;
      }
      m_settings.bank_1         = BANK_INVALID_APP;
      m_settings.sd_image_size  = 0;
      m_settings.bl_image_size  = 0;
      m_settings.app_image_size = 0;
      m_update_status           = BOOTLOADER_SETTINGS_SAVING;
      bootloader_settings_save(&m_settings);
      break;

    case DFU_TIMEOUT:
      ldfu_transport_close();
      m_update_status = BOOTLOADER_TIMEOUT;
      break;

    case DFU_BANK_0_ERASED:
      m_settings.bank_0_crc  = 0;
      m_settings.bank_0_size = 0;
      m_settings.bank_0      = BANK_INVALID_APP;
      m_settings.bank_1      = p->bank_1;
      bootloader_settings_save(&m_settings);
      break;

    case DFU_RESET:
      m_update_status = BOOTLOADER_RESET;
      break;

    default:
      break;
  }
}

bool bootloader_dfu_sd_in_progress(void)
{
  bootloader_settings_t const *p;
  bootloader_util_settings_get(&p);
  return p->bank_0 == BANK_VALID_SD || p->bank_1 == BANK_VALID_BOOT;
}

void bootloader_settings_get(bootloader_settings_t *const s)
{
  bootloader_settings_t const *p;
  bootloader_util_settings_get(&p);
  *s = *p;
}

//--------------------------------------------------------------------+
// Reset: every static of the code above back to its start value
//--------------------------------------------------------------------+
static void bl_reset_statics(void)
{
  // ldfu_transport.c
  s_radio_dfu      = false;
  s_token_required = false;
  memset(s_token, 0, sizeof(s_token));
  s_freq_hz        = LDFU_DEFAULT_FREQ_HZ;
  s_target_id      = 0;
  s_app_valid      = false;
  s_state          = 0;
  s_fail_status    = 0;
  s_session_id     = 0;
#ifdef SIM_BL_V1
  memset(s_session_token, 0, sizeof(s_session_token));
#else
  memset(s_nonce, 0, sizeof(s_nonce));
  memset(s_start_nonce, 0, sizeof(s_start_nonce));
  memset(s_sha, 0, sizeof(s_sha));
#endif
  s_mode           = 0;
  s_size = s_crc = s_chunks = s_base = s_bitmap = 0;
  memset(s_init, 0, sizeof(s_init));
  s_init_len       = 0;
  memset(s_slots, 0, sizeof(s_slots));
  memset(s_frame_w, 0, sizeof(s_frame_w));
  s_last_rx = s_next_beacon = 0;
  s_last_rssi      = 0;
  s_beacon_seq     = 0;
  s_rng            = 0;
  s_ms             = 0;
  memset(&s_tick_timer_data, 0, sizeof(s_tick_timer_data));

  // dfu_single_bank.c, dfu_bank_internal.h
  m_dfu_state          = DFU_STATE_INIT_ERROR;
  m_image_size         = 0;
  memset(&m_start_packet, 0, sizeof(m_start_packet));
  memset(m_init_packet, 0, sizeof(m_init_packet));
  m_init_packet_length = 0;
  m_image_crc          = 0;
  memset(&m_storage_handle_app, 0, sizeof(m_storage_handle_app));
  mp_storage_handle_active = NULL;
  m_data_pkt_cb        = NULL;
  memset(&m_functions, 0, sizeof(m_functions));
  m_data_received      = 0;
  dfu_page_erased      = NULL;
  dfu_image_page_count = 0;
  dfu_base_address     = 0;

  // dfu_init.c
  memset(m_extended_packet, 0, sizeof(m_extended_packet));
  m_extended_packet_length = 0;

  // flash_nrf5x.c
  _fl_addr = FLASH_CACHE_INVALID_ADDR;
  memset(_fl_buf, 0, sizeof(_fl_buf));

  // bootloader.c
  dfu_startup_packet_received = false;
  m_update_status = BOOTLOADER_UPDATING;
  memset(&m_settings, 0, sizeof(m_settings));

  // app_timer
  memset(s_timers, 0, sizeof(s_timers));
  s_n_timers = 0;
}

//--------------------------------------------------------------------+
// Simulator entry points (sim_bl.h)
//--------------------------------------------------------------------+
#include "sim_bl.h"

#define DFU_MAGIC_OTA_RESET 0xA8

int  sim_bl_mode = SIM_BL_OFF;
bool sim_bl_buttons;          // DFU + FRESET held at the start
static jmp_buf s_jmp;

void sim_bl_unwind(void)
{
  longjmp(s_jmp, 1);
}

// main.c from board_init() to the end of check_dfu_mode(), radio DFU only.
static void bl_main(void)
{
  bl_reset_statics();
  sim_led_state(STATE_BOOTLOADER_STARTED);

  if (bootloader_dfu_sd_in_progress())
  {
    bool const radio_bl = ldfu_bl_staged();
    sim_led_state(STATE_WRITING_STARTED);
    if (!radio_bl) sim_fatal("SoftDevice / UF2 bootloader update pending (not simulated)", 0, __FILE__, __LINE__);
    if (dfu_bl_image_validate() != NRF_SUCCESS) (void) dfu_bl_image_swap();
    dfu_update_status_t st = { 0 };
    st.status_code = DFU_UPDATE_SD_SWAPPED;   // bootloader_dfu_sd_update_finalize()
    bootloader_dfu_update_process(st);
    ldfu_bl_stage_clear();
    sim_led_state(STATE_WRITING_FINISHED);
  }

  uint32_t gpregret = NRF_POWER->GPREGRET;
  if (ldfu_request_take()) gpregret = DFU_MAGIC_OTA_RESET;
  if (gpregret == DFU_MAGIC_OTA_RESET && !ldfu_params_present() && bootloader_app_is_valid())
  {
    NRF_POWER->GPREGRET = 0;
    gpregret = 0;
  }
  bool const buttons   = sim_bl_buttons;
  bool const dfu_start = (gpregret == DFU_MAGIC_OTA_RESET) || buttons;
  if (dfu_start) NRF_POWER->GPREGRET = 0;

  if (dfu_start || !bootloader_app_is_valid())
  {
    sim_led_state(STATE_BLE_DISCONNECTED);
    ldfu_params_take(buttons);
    if (dfu_init() != NRF_SUCCESS) sim_fatal("dfu_init", 0, __FILE__, __LINE__);
    if (ldfu_transport_update_start() != NRF_SUCCESS) sim_fatal("ldfu_transport_update_start", 0, __FILE__, __LINE__);
    sim_bl_mode = SIM_BL_DFU;
  }
  else
  {
    sim_bl_mode = SIM_BL_APP;
  }
}

int sim_bl_boot(void)
{
  if (setjmp(s_jmp)) return -1;   // power cut or chip reset meanwhile: the world set the mode
  bl_main();
  return 0;
}

int sim_bl_step(void)
{
  if (setjmp(s_jmp)) return -1;
  timers_run();
  ldfu_transport_task();
  // wait_for_events() returns, then main.c resets (is_radio_dfu)
  if (m_update_status == BOOTLOADER_COMPLETE || m_update_status == BOOTLOADER_TIMEOUT ||
      m_update_status == BOOTLOADER_RESET)
  {
    return 1;
  }
  return 0;
}

// For the checks of the scenarios
int      sim_bl_state(void)        { return s_state; }
uint32_t sim_bl_target_id(void)    { return s_target_id; }
bool     sim_bl_token_required(void) { return s_token_required; }
uint32_t sim_bl_freq_hz(void)      { return s_freq_hz; }
uint32_t sim_bl_base(void)         { return s_base; }
bool     sim_bl_record_present(void)
{
  ldfu_record_t r;
  return record_get(&r);
}
uint32_t sim_bl_stage_addr(void)   { return BL_STAGE; }
#ifdef SIM_BL_V1
int      sim_bl_protocol(void)     { return 1; }
#else
int      sim_bl_protocol(void)     { return LDFU_PROTOCOL_VERSION; }
#endif
