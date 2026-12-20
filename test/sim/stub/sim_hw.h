/*
 * LDFU simulator: the simulated nRF52840 (flash, RAM, time) as the bootloader
 * code sees it. MIT License, see LICENSE.
 *
 * The bootloader code uses absolute addresses (settings page, staging area,
 * the hand-over block at 0x20007F80). The simulator maps its flash and RAM at
 * fixed addresses below 4 GiB so that these addresses and the casts between
 * pointers and uint32_t work unchanged: RAM at 0x20000000 as on the chip, the
 * flash at SIM_FLASH_BASE (address 0 cannot be mapped on a host).
 */
#ifndef SIM_HW_H
#define SIM_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_RAM_BASE    0x20000000u
#define SIM_RAM_SIZE    0x00040000u
#define SIM_FLASH_BASE  0x30000000u
#define SIM_FLASH_SIZE  0x00100000u
#define SIM_FLASH(off)  (SIM_FLASH_BASE + (uint32_t)(off))
#define SIM_PAGE_SIZE   0x1000u

// nRF52840 flash timing (product specification, maximum values)
#define SIM_PAGE_ERASE_US  85000u
#define SIM_WORD_WRITE_US  41u

// Board of the simulated repeater (its LDFU board id and bootloader tag)
#define SIM_BOARD_ID       5

// Bootloader side hooks, implemented by the world (world.cpp)
void     sim_bl_spend_us(uint32_t us);            // the CPU is blocked; a power cut may hit (no return then)
void     sim_flash_page_erase(uint32_t addr);
void     sim_flash_word_write(uint32_t addr, uint32_t value);
int      sim_bl_radio_send(uint8_t const *buf, size_t len);
int      sim_bl_radio_poll(uint8_t *buf, size_t cap, size_t *len, int8_t *rssi);
void     sim_bl_radio_rx_start(void);
void     sim_bl_radio_sleep(void);
void     sim_fatal(char const *what, uint32_t code, char const *file, int line);
void     sim_led_state(uint32_t state);
void     sim_random(uint8_t *out, size_t len);      // hardware RNG of the repeater

#ifdef __cplusplus
}
#endif

#endif
