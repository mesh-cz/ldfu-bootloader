/*
 * LDFU - SHA-256 and HMAC-SHA256 (FIPS 180-4, RFC 2104), small and portable.
 * MIT License, see LICENSE.
 *
 * The same two files build in the LDFU bootloader (C) and in the LDFU updater
 * (Arduino, C++): keep them identical (test/sim/sync_updater.sh checks it).
 */
#ifndef LDFU_SHA256_H
#define LDFU_SHA256_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LDFU_SHA256_LEN 32u

typedef struct
{
  uint32_t h[8];
  uint32_t total;     // bytes hashed so far (images are far below 4 GiB)
  uint8_t  buf[64];
  uint8_t  fill;
} ldfu_sha256_t;

void ldfu_sha256_init(ldfu_sha256_t *c);
void ldfu_sha256_update(ldfu_sha256_t *c, void const *data, uint32_t len);
void ldfu_sha256_final(ldfu_sha256_t *c, uint8_t out[LDFU_SHA256_LEN]);

// key: at most 64 bytes (LDFU uses the 8-byte session token).
void ldfu_hmac_sha256(uint8_t const *key, uint32_t key_len, void const *msg, uint32_t msg_len,
                      uint8_t out[LDFU_SHA256_LEN]);

#ifdef __cplusplus
}
#endif

#endif
