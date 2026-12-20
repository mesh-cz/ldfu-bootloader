/* LDFU simulator: MBR commands. sd_mbr_command() is the world's MBR (world.cpp). */
#ifndef SIM_NRF_MBR_H
#define SIM_NRF_MBR_H

#include <stdint.h>
#include "sim_hw.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MBR_SIZE             SIM_FLASH(0x1000)
#define MBR_BOOTLOADER_ADDR  SIM_FLASH(0xFF8)
#define MBR_PARAM_PAGE_ADDR  SIM_FLASH(0xFFC)

enum
{
  SD_MBR_COMMAND_COPY_BL,
  SD_MBR_COMMAND_COPY_SD,
  SD_MBR_COMMAND_INIT_SD,
  SD_MBR_COMMAND_COMPARE,
  SD_MBR_COMMAND_VECTOR_TABLE_BASE_SET,
  SD_MBR_COMMAND_IRQ_FORWARD_ADDRESS_SET,
};

typedef struct { uint32_t *src; uint32_t *dst; uint32_t len; } sd_mbr_command_copy_sd_t;
typedef struct { uint32_t *ptr1; uint32_t *ptr2; uint32_t len; } sd_mbr_command_compare_t;
typedef struct { uint32_t *bl_src; uint32_t bl_len; } sd_mbr_command_copy_bl_t;
typedef struct { uint32_t address; } sd_mbr_command_irq_forward_address_set_t;

typedef struct
{
  uint32_t command;
  union
  {
    sd_mbr_command_copy_sd_t                 copy_sd;
    sd_mbr_command_compare_t                 compare;
    sd_mbr_command_copy_bl_t                 copy_bl;
    sd_mbr_command_irq_forward_address_set_t irq_forward_address_set;
  } params;
} sd_mbr_command_t;

uint32_t sd_mbr_command(sd_mbr_command_t *param);

#ifdef __cplusplus
}
#endif

#endif
