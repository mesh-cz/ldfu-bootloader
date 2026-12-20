// LDFU updater: firmware slots in LittleFS. Slot n (1..STORE_SLOTS) is
// /fw<n>.bin (image), /fw<n>.dat (Nordic init packet) and /fw<n>.meta (CRC32,
// name, type: app or bl). Uploaded over the link in base64 lines: put dat,
// w..., end, then put bin (application) or put bl (LDFU bootloader), w...,
// end; the image end stores both in a free slot (or in the slot that holds
// the same image already).
#pragma once
#include <stddef.h>
#include <stdint.h>

#define STORE_SLOTS    8
#define STORE_NAME_MAX 100

namespace store
{
  struct Info
  {
    bool     present;
    uint8_t  slot;
    uint32_t size;
    uint32_t crc;
    uint32_t dat_len;
    bool     bootloader;   // LDFU bootloader image (START mode 0x02), else application
    char     name[STORE_NAME_MAX];
  };

  bool     begin();                    // mounts; moves a firmware of updater 0.2 into slot 1
  bool     info(uint8_t slot, Info *out);
  int      count();
  uint32_t free_bytes();
  void     list();                     // emits "fw" per slot, then "fw_end"
  bool     remove(uint8_t slot);

  // Upload. kind: "dat", then "bin" (application) or "bl" (bootloader).
  // Each call emits its own answer.
  void put(const char *kind, uint32_t size, const char *name);
  void write(uint32_t offset, const char *b64);
  void end(uint32_t crc);

  // Reads for the session.
  size_t read_bin(uint8_t slot, uint32_t offset, uint8_t *buf, size_t len);
  size_t read_dat(uint8_t slot, uint8_t *buf, size_t cap);
}
