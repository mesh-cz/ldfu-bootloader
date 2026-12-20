/*
 * LDFU - firmware update over the SX1262 radio (GFSK) for nRF52840 repeaters.
 * Compile-time configuration. MIT License, see LICENSE.
 */
#ifndef LDFU_CONFIG_H
#define LDFU_CONFIG_H

#include <stdint.h>
#include "boards.h"   // ldfu_board.h may override the defaults below

#define LDFU_PROTOCOL_VERSION       2u      // 1.1.0+; 1.0.x speaks version 1

// Protocol v2: beacon nonce, START proof (truncated HMAC-SHA256 of the token)
#define LDFU_NONCE_LEN              8u
#define LDFU_MAC_LEN                16u

// Default channel: 869.525 MHz sits between the Czech MeshCore preset
// (869.432 MHz / BW 62.5 kHz) and the EU MeshCore default (869.618 MHz /
// BW 62.5 kHz), inside the 869.40-869.65 MHz sub-band. The repeater can pass
// another frequency with `start ldfu ota <freq>`.
#ifndef LDFU_DEFAULT_FREQ_HZ
#define LDFU_DEFAULT_FREQ_HZ        869525000u
#endif

// GFSK 50 kbps, deviation 12.5 kHz, BT 0.5: about 75 kHz occupied bandwidth.
#define LDFU_BITRATE_BPS            50000u
#define LDFU_DEVIATION_HZ           12500u
#define LDFU_RX_BW_REG              0x0Bu   // SX126x GFSK RX bandwidth 117.3 kHz
#define LDFU_PREAMBLE_BITS          32u
#define LDFU_SYNC_WORD_0            0x4Cu   // 'L'
#define LDFU_SYNC_WORD_1            0x44u   // 'D'

// Transfer (protocol specification v1, section 3). Chunk payloads are a
// multiple of 4 bytes: the DFU core takes 32-bit words.
#define LDFU_MAX_FRAME              255u
#define LDFU_HDR_LEN                8u
#define LDFU_CHUNK_LEN              240u
#define LDFU_WINDOW                 32u     // chunks buffered ahead of a gap (bitmap width)
#define LDFU_INIT_MAX               64u     // Nordic init packet (DFU core buffer)

// Timing (specification sections 4, 5 and 6.2)
#define LDFU_BEACON_INTERVAL_MS     3000u
#define LDFU_BEACON_JITTER_MS       500u
#define LDFU_BEACON_SLOW_MS         10000u   // after LDFU_BEACON_FAST_PERIOD_MS without a session
#define LDFU_BEACON_FAST_PERIOD_MS  3600000u
#define LDFU_SESSION_TIMEOUT_MS     60000u   // no frame of the active session -> suspend
#define LDFU_TURNAROUND_MS          5u       // gap before answering, lets the updater switch to RX
#define LDFU_ERASE_MS_PER_PAGE      90u      // hold_ms estimate, nRF52840 page erase is 85 ms max
#ifndef LDFU_IDLE_TIMEOUT_MS
#define LDFU_IDLE_TIMEOUT_MS        600000u  // no START in 10 min + valid app -> back to app
#endif

// Transmit power of the repeater's own frames (beacons, ACKs), SX1262 dBm.
// Boards with an external PA (EBYTE E22P) override this in board.h.
#ifndef LDFU_TX_POWER_DBM
#define LDFU_TX_POWER_DBM           22
#endif

// Board model announced in beacons (set per board in board.mk). 0 = unknown.
#ifndef LDFU_BOARD_ID
#define LDFU_BOARD_ID               0u
#endif

#endif
