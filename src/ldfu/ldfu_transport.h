/*
 * LDFU - radio DFU transport for the SDK11 DFU core.
 * MIT License, see LICENSE.
 */
#ifndef LDFU_TRANSPORT_H
#define LDFU_TRANSPORT_H

#include <stdbool.h>
#include <stdint.h>

// Chooses frequency and session token before ldfu_transport_update_start():
// the hand-over block left by the application (cleared here), otherwise the
// token record in flash when there is no valid application. physical_access
// (DFU + FRESET buttons) needs no token.
void     ldfu_params_take(bool physical_access);

// True when the application left a valid hand-over block (`start ldfu ota`).
// Does not clear it.
bool     ldfu_params_present(void);

// 1.0.0rc.9+: takes the newest `start ldfu ota` request from flash (request
// slots, ldfu_params.h) into the hand-over block and marks every written slot
// taken. True when there was a valid request. Call before the SoftDevice is
// enabled (NVMC writes).
bool     ldfu_request_take(void);

uint32_t ldfu_transport_update_start(void);
uint32_t ldfu_transport_close(void);

// Polled from the bootloader main loop (wait_for_events).
void     ldfu_transport_task(void);

// True while the bootloader runs radio DFU (instead of USB DFU).
bool     is_radio_dfu(void);

// Writes the bootloader settings page (replaces erase + write in
// bootloader_settings_save). Keeps the token record while the settings do not
// mark a valid application, drops it once they do.
void     ldfu_settings_write(void const *settings);

// Reloads every watchdog channel; for long flash operations.
void     ldfu_wdt_feed(void);

// Radio bootloader update (START mode 0x02). ldfu_bl_staged(): the settings
// mark a bootloader staged by LDFU, still to be copied (read it before
// bootloader_dfu_sd_update_finalize() clears that). ldfu_bl_stage_clear()
// erases the staged copy once the new bootloader runs.
bool     ldfu_bl_staged(void);
void     ldfu_bl_stage_clear(void);

#endif
