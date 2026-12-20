/*
 * LDFU simulator: dfu_types.h of the SDK11 DFU core with the addresses of the
 * simulated flash. Types and constants as in
 * lib/sdk11/components/libraries/bootloader_dfu/dfu_types.h (nRF52840, S140
 * 6.1.1 present, DFU_APP_DATA_RESERVED 10 pages). Same include guard: this
 * file is found first, the original is skipped.
 */
#ifndef DFU_TYPES_H__
#define DFU_TYPES_H__

#include <stdbool.h>
#include <stdint.h>
#include "nrf_sdm.h"
#include "nrf_mbr.h"
#include "nrf.h"
#include "app_util.h"

#define CODE_REGION_1_START                 SIM_FLASH(0x26000)   // after MBR + S140 6.1.1
#define SOFTDEVICE_REGION_START             MBR_SIZE
#define CODE_PAGE_SIZE                      0x1000
#define BOOTLOADER_REGION_START             SIM_FLASH(0xF4000)
#define BOOTLOADER_MBR_PARAMS_PAGE_ADDRESS  SIM_FLASH(0xFE000)
#define BOOTLOADER_SETTINGS_ADDRESS         SIM_FLASH(0xFF000)

#ifndef DFU_APP_DATA_RESERVED
#define DFU_APP_DATA_RESERVED               (10 * 4096)
#endif

#define DFU_REGION_TOTAL_SIZE           (BOOTLOADER_REGION_START - CODE_REGION_1_START)
#define DFU_IMAGE_MAX_SIZE_FULL         (DFU_REGION_TOTAL_SIZE - DFU_APP_DATA_RESERVED)
#define DFU_BL_IMAGE_MAX_SIZE           (BOOTLOADER_MBR_PARAMS_PAGE_ADDRESS - BOOTLOADER_REGION_START)
#define DFU_BANK_0_REGION_START         CODE_REGION_1_START
#define EMPTY_FLASH_MASK                0xFFFFFFFF

#define INVALID_PACKET                  0x00
#define INIT_PACKET                     0x01
#define STOP_INIT_PACKET                0x02
#define START_PACKET                    0x03
#define DATA_PACKET                     0x04
#define STOP_DATA_PACKET                0x05

#define DFU_UPDATE_SD                   0x01
#define DFU_UPDATE_BL                   0x02
#define DFU_UPDATE_APP                  0x04

#define DFU_INIT_RX                     0x00
#define DFU_INIT_COMPLETE               0x01

static inline bool is_sd_existed(void) { return true; }

typedef struct
{
    uint8_t  dfu_update_mode;
    uint32_t sd_image_size;
    uint32_t bl_image_size;
    uint32_t app_image_size;
} dfu_start_packet_t;

typedef struct
{
    uint32_t   packet_length;
    uint32_t * p_data_packet;
} dfu_data_packet_t;

typedef struct
{
    uint32_t   packet_type;
    union
    {
        dfu_data_packet_t    data_packet;
        dfu_start_packet_t * start_packet;
    } params;
} dfu_update_packet_t;

typedef enum
{
    DFU_UPDATE_APP_COMPLETE,
    DFU_UPDATE_SD_COMPLETE,
    DFU_UPDATE_SD_SWAPPED,
    DFU_UPDATE_BOOT_COMPLETE,
    DFU_BANK_0_ERASED,
    DFU_TIMEOUT,
    DFU_RESET,
    DFU_UF2_BOOTLOADER_COMPLETE
} dfu_update_status_code_t;

typedef struct
{
    dfu_update_status_code_t status_code;
    uint16_t                 app_crc;
    uint32_t                 sd_size;
    uint32_t                 bl_size;
    uint32_t                 app_size;
    uint32_t                 sd_image_start;
} dfu_update_status_t;

typedef void (*dfu_complete_handler_t)(dfu_update_status_t dfu_update_status);

#endif // DFU_TYPES_H__
