/* LDFU simulator: the helpers of the SDK app_util.h that the DFU code uses. */
#ifndef SIM_APP_UTIL_H
#define SIM_APP_UTIL_H

#include <stdbool.h>
#include <stdint.h>
#include "nrf.h"

#ifndef STATIC_ASSERT
#ifdef __cplusplus
#define STATIC_ASSERT(x) static_assert((x), #x)
#else
#define STATIC_ASSERT(x) _Static_assert((x), #x)
#endif
#endif

#define NRFX_CEIL_DIV(a, b)  (((a) + (b) - 1) / (b))

static inline uint16_t uint16_decode(uint8_t const *p)
{
  return (uint16_t)(p[0] | (p[1] << 8));
}

static inline bool is_word_aligned(void const *p)
{
  return (((uintptr_t) p) & 0x03) == 0;
}

#endif
