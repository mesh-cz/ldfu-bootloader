// LDFU updater: helpers shared by the modules.
#pragma once
#include <stddef.h>
#include <stdint.h>

// One JSON object per line on the USB serial port, the Bluetooth link and the
// pages connected over Wi-Fi (the web pages parse them).
void     emit(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void     emit_error(const char *msg);

uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len);   // start with 0

static inline uint32_t rd32(const uint8_t *p)
{
  return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}

static inline uint16_t rd16(const uint8_t *p)
{
  return (uint16_t)(p[0] | (p[1] << 8));
}

static inline void wr32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t) v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static inline void wr16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t) v; p[1] = (uint8_t)(v >> 8);
}
