/* LDFU simulator: APP_ERROR_CHECK resets the chip; the simulator reports it. */
#ifndef SIM_APP_ERROR_H
#define SIM_APP_ERROR_H

#include <stdint.h>
#include "sim_hw.h"
#include "nrf_error.h"

#define APP_ERROR_CHECK(err_code) \
  do { uint32_t const e__ = (err_code); if (e__ != NRF_SUCCESS) sim_fatal("APP_ERROR_CHECK", e__, __FILE__, __LINE__); } while (0)

#endif
