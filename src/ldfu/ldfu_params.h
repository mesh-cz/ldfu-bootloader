/*
 * LDFU - hand-over block from the MeshCore application to the bootloader.
 * MIT License, see LICENSE.
 *
 * The application (`start ldfu ota [freq]`) fills this block in RAM that the
 * bootloader never initialises, sets GPREGRET to 0xA8 and resets. The same
 * layout is used on the firmware side; keep both in sync.
 *
 * From 1.0.0rc.9 the firmware also writes the request to flash (request slots
 * below): a power-on or brown-out reset clears GPREGRET and RAM, the flash
 * request survives it.
 */
#ifndef LDFU_PARAMS_H
#define LDFU_PARAMS_H

#include <stdbool.h>
#include <stdint.h>

#define LDFU_PARAMS_ADDR    0x20007F80u   // bootloader NOINIT region (unused without BLE DFU)
#define LDFU_PARAMS_MAGIC   0x5546444Cu   // "LDFU"
#define LDFU_TOKEN_LEN      8u

typedef struct
{
  uint32_t magic;
  uint32_t freq_hz;                 // 0 = bootloader default
  uint8_t  token[LDFU_TOKEN_LEN];   // session token shown to the admin
  uint32_t check;                   // magic ^ freq_hz ^ token words ^ 0xA5A5A5A5
} ldfu_params_t;

static inline uint32_t ldfu_params_check(ldfu_params_t const *p)
{
  uint32_t t0 = (uint32_t)p->token[0] | ((uint32_t)p->token[1] << 8) | ((uint32_t)p->token[2] << 16) | ((uint32_t)p->token[3] << 24);
  uint32_t t1 = (uint32_t)p->token[4] | ((uint32_t)p->token[5] << 8) | ((uint32_t)p->token[6] << 16) | ((uint32_t)p->token[7] << 24);
  return p->magic ^ p->freq_hz ^ t0 ^ t1 ^ 0xA5A5A5A5u;
}

// Token record (specification 7.2): kept in the bootloader settings page while
// an image is being written, so the token survives a reset or power loss.
#define LDFU_RECORD_OFFSET  0x800u        // from BOOTLOADER_SETTINGS_ADDRESS
#define LDFU_RECORD_MAGIC   0x544C444Cu   // "LDLT"

typedef struct
{
  uint32_t magic;
  uint32_t freq_hz;
  uint8_t  token[LDFU_TOKEN_LEN];
  uint32_t image_crc;               // CRC32 of the image being written
  uint32_t crc;                     // CRC32 of the fields above
} ldfu_record_t;

// Request slots (1.0.0rc.9+): `start ldfu ota` in flash, in the bootloader
// settings page after the token record. The firmware writes the first free
// slot (all 32 bytes 0xFF) with the NVMC, magic last, and never erases the
// page. The bootloader takes the newest valid request at the next start,
// whatever the reset was, and marks every written slot taken (magic 0, a second
// write of that word, no erase). It rewrites the page only when no slot is
// free any more; every settings save frees all slots as well.
#define LDFU_REQUEST_OFFSET 0xC00u        // from BOOTLOADER_SETTINGS_ADDRESS
#define LDFU_REQUEST_SLOT   32u           // bytes per slot
#define LDFU_REQUEST_SLOTS  32u           // 0xC00 - 0xFFF
#define LDFU_REQUEST_MAGIC  0x5152444Cu   // "LDRQ"; 0 = taken, 0xFFFFFFFF = free

typedef struct
{
  uint32_t magic;
  uint32_t freq_hz;                 // 0 = bootloader default
  uint8_t  token[LDFU_TOKEN_LEN];
  uint32_t crc;                     // CRC32 of the fields above
} ldfu_request_t;                   // 20 bytes, the rest of the slot stays 0xFF

#endif
