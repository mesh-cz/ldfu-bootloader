/* LDFU simulator: NVMC on the simulated flash (NOR: a write only clears bits). */
#ifndef SIM_NRFX_NVMC_H
#define SIM_NRFX_NVMC_H

#include <stdbool.h>
#include <stdint.h>
#include "sim_hw.h"

typedef uint32_t nrfx_err_t;

static inline nrfx_err_t nrfx_nvmc_page_erase(uint32_t address)
{
  sim_flash_page_erase(address);
  return 0;
}

static inline void nrfx_nvmc_word_write(uint32_t address, uint32_t value)
{
  sim_flash_word_write(address, value);
}

static inline void nrfx_nvmc_words_write(uint32_t address, void const *src, uint32_t num_words)
{
  uint32_t const *w = (uint32_t const *) src;
  for (uint32_t i = 0; i < num_words; i++) sim_flash_word_write(address + 4 * i, w[i]);
}

static inline bool nrfx_nvmc_write_done_check(void) { return true; }

#endif
