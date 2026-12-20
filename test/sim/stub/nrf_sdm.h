/* LDFU simulator: SoftDevice info as the DFU core asks for it (S140 6.1.1). */
#ifndef SIM_NRF_SDM_H
#define SIM_NRF_SDM_H

#include "sim_hw.h"
#include "nrf_error.h"

#define SD_SIZE_GET(baseaddr)  (SIM_FLASH(0x26000) - SIM_FLASH_BASE)
#define SD_FWID_GET(baseaddr)  ((uint16_t) 0x00B6)

#endif
