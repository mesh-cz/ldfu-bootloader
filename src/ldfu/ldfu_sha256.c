/*
 * LDFU - SHA-256 and HMAC-SHA256 (FIPS 180-4, RFC 2104), small and portable.
 * MIT License, see LICENSE.
 *
 * The same two files build in the LDFU bootloader (C) and in the LDFU updater
 * (Arduino, C++): keep them identical (test/sim/sync_updater.sh checks it).
 */
#include "ldfu_sha256.h"

#include <string.h>

static uint32_t const K[64] = {
  0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
  0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
  0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
  0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
  0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
  0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
  0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
  0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(ldfu_sha256_t *c, uint8_t const *p)
{
  uint32_t w[64];
  uint32_t s[8];
  uint32_t i;

  for (i = 0; i < 16; i++)
  {
    w[i] = ((uint32_t) p[4 * i] << 24) | ((uint32_t) p[4 * i + 1] << 16) | ((uint32_t) p[4 * i + 2] << 8) | p[4 * i + 3];
  }
  for (i = 16; i < 64; i++)
  {
    uint32_t const s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t const s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }

  memcpy(s, c->h, sizeof(s));
  for (i = 0; i < 64; i++)
  {
    uint32_t const t1 = s[7] + (ROR(s[4], 6) ^ ROR(s[4], 11) ^ ROR(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) +
                        K[i] + w[i];
    uint32_t const t2 = (ROR(s[0], 2) ^ ROR(s[0], 13) ^ ROR(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
    for (uint32_t j = 7; j > 0; j--) s[j] = s[j - 1];
    s[4] += t1;
    s[0] = t1 + t2;
  }
  for (i = 0; i < 8; i++) c->h[i] += s[i];
}

void ldfu_sha256_init(ldfu_sha256_t *c)
{
  static uint32_t const H0[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
  };
  memcpy(c->h, H0, sizeof(H0));
  c->total = 0;
  c->fill  = 0;
}

void ldfu_sha256_update(ldfu_sha256_t *c, void const *data, uint32_t len)
{
  uint8_t const *p = (uint8_t const *) data;
  c->total += len;
  while (len)
  {
    uint32_t n = 64u - c->fill;
    if (n > len) n = len;
    memcpy(&c->buf[c->fill], p, n);
    c->fill = (uint8_t)(c->fill + n);
    p += n;
    len -= n;
    if (c->fill == 64)
    {
      block(c, c->buf);
      c->fill = 0;
    }
  }
}

void ldfu_sha256_final(ldfu_sha256_t *c, uint8_t out[LDFU_SHA256_LEN])
{
  uint32_t const bits_hi = c->total >> 29;
  uint32_t const bits_lo = c->total << 3;
  uint8_t i;

  c->buf[c->fill++] = 0x80;
  if (c->fill > 56)
  {
    memset(&c->buf[c->fill], 0, 64u - c->fill);
    block(c, c->buf);
    c->fill = 0;
  }
  memset(&c->buf[c->fill], 0, 56u - c->fill);
  for (i = 0; i < 4; i++)
  {
    c->buf[56 + i] = (uint8_t)(bits_hi >> (24 - 8 * i));
    c->buf[60 + i] = (uint8_t)(bits_lo >> (24 - 8 * i));
  }
  block(c, c->buf);
  for (i = 0; i < 32; i++) out[i] = (uint8_t)(c->h[i / 4] >> (24 - 8 * (i % 4)));
}

void ldfu_hmac_sha256(uint8_t const *key, uint32_t key_len, void const *msg, uint32_t msg_len,
                      uint8_t out[LDFU_SHA256_LEN])
{
  uint8_t pad[64];
  ldfu_sha256_t c;
  uint32_t i;

  memset(pad, 0x36, sizeof(pad));
  for (i = 0; i < key_len && i < 64; i++) pad[i] ^= key[i];
  ldfu_sha256_init(&c);
  ldfu_sha256_update(&c, pad, 64);
  ldfu_sha256_update(&c, msg, msg_len);
  ldfu_sha256_final(&c, out);

  for (i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5c;
  ldfu_sha256_init(&c);
  ldfu_sha256_update(&c, pad, 64);
  ldfu_sha256_update(&c, out, LDFU_SHA256_LEN);
  ldfu_sha256_final(&c, out);
}
