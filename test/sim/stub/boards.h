/* LDFU simulator: the board of the simulated repeater. */
#ifndef SIM_BOARDS_H
#define SIM_BOARDS_H

#include <stdbool.h>
#include <stdint.h>
#include "sim_hw.h"
#include "nrf.h"

#define LDFU_BOARD_ID  SIM_BOARD_ID

enum
{
  STATE_BOOTLOADER_STARTED = 0,
  STATE_USB_MOUNTED,
  STATE_USB_UNMOUNTED,
  STATE_FACTORY_RESET_STARTED,
  STATE_FACTORY_RESET_FINISHED,
  STATE_WRITING_STARTED,
  STATE_WRITING_FINISHED,
  STATE_BLE_CONNECTED,
  STATE_BLE_DISCONNECTED,
};

#define led_state(s)  sim_led_state(s)
#define PRINTF(...)   do { } while (0)

#define MK_BOOTLOADER_VERSION  ((1u << 16) + (0u << 8) + 1u)   // as the Makefile builds it

#endif
