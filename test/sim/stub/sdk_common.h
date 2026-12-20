/* LDFU simulator: sdk_common.h (error checks of sdk_macros.h). */
#ifndef SIM_SDK_COMMON_H
#define SIM_SDK_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "nrf_error.h"
#include "app_util.h"

#define NRF_MODULE_ENABLED(module) 1

#define VERIFY_SUCCESS(err_code) do { uint32_t const e__ = (err_code); if (e__ != NRF_SUCCESS) return e__; } while (0)
#define VERIFY_PARAM_NOT_NULL(p) do { if ((p) == NULL) return NRF_ERROR_NULL; } while (0)

#endif
