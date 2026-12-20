// LDFU updater: protocol constants (repository LDFU, docs/PROTOCOL.md, versions 1 and 2).
#pragma once
#include <stdint.h>

#include "board.h"   // pins of the board this build is for

// Physical layer (section 1)
#define LDFU_DEFAULT_FREQ_HZ   869525000u
#define LDFU_BITRATE_KBPS      50.0f
#define LDFU_DEVIATION_KHZ     12.5f
#define LDFU_RX_BW_KHZ         117.3f
#define LDFU_PREAMBLE_BITS     32
#define LDFU_TCXO_V            1.8f
#define LDFU_DEFAULT_POWER     22      // SX1262 dBm (board.h: LDFU_TX_NOTE)
#define LDFU_LBT_DBM           (-95.0f)

// Frames (section 2)
#define LDFU_PROTOCOL_VERSION  2       // newest spoken; LDFU 1.0.x bootloaders speak 1
#define LDFU_NONCE_LEN         8       // v2: beacon / ACK nonce
#define LDFU_MAC_LEN           16      // v2: START proof
#define LDFU_HDR_LEN           8
#define LDFU_MAX_FRAME         255
#define LDFU_TOKEN_LEN         8
#define LDFU_INIT_MAX          64
#define LDFU_BL_MAX            40960   // bootloader image (START mode 0x02), LDFU 1.0.0rc.6+
#define LDFU_CHUNK_LEN         240
#define LDFU_WINDOW            16      // chunks per window (repeater buffers 32)
#define LDFU_WINDOW_MAX        32

enum : uint8_t
{
  T_BEACON      = 0x01,
  T_START       = 0x10,
  T_DATA        = 0x12,
  T_DATA_ACKREQ = 0x13,
  T_FINISH      = 0x14,
  T_ABORT       = 0x15,
  T_POLL        = 0x16,
  T_ACK         = 0x20,
};

enum : uint8_t
{
  ST_OK = 0, ST_BUSY_ERASE, ST_BAD_TOKEN, ST_BAD_STATE, ST_BAD_PARAM, ST_TOO_LARGE,
  ST_DFU_ERROR, ST_INCOMPLETE, ST_BAD_CRC, ST_INVALID_IMAGE,
};

// Timing (sections 6.1, 6.2)
#define LDFU_SCAN_DWELL_MS     4000u
#define LDFU_ACK_WAIT_MS       300u
#define LDFU_FINISH_WAIT_MS    5000u   // the repeater hashes the whole image first (CRC32 v1, SHA-256 v2)
#define LDFU_START_WAIT_MS     1000u
#define LDFU_START_TRIES       5
#define LDFU_START_PATIENCE_MS 30000u  // START answer lost before the erase: the repeater erases up to
                                       // ~20 s without listening, so keep asking past that
#define LDFU_POLL_TRIES        10
#define LDFU_POLL_PAUSE_MS     2000u
#define LDFU_SESSION_TIMEOUT_MS 60000u
