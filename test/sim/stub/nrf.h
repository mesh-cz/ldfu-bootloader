/* LDFU simulator: the few nRF52840 registers the radio DFU code reads. */
#ifndef SIM_NRF_H
#define SIM_NRF_H

#include <stdbool.h>
#include <stdint.h>
#include "sim_hw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint32_t DEVICEID[2]; uint32_t DEVICEADDR[2]; } sim_ficr_t;
typedef struct { uint32_t NRFFW[15]; } sim_uicr_t;
typedef struct { uint32_t GPREGRET; uint32_t RESETREAS; } sim_power_t;

extern sim_ficr_t  sim_ficr;
extern sim_uicr_t  sim_uicr;
extern sim_power_t sim_power;

#define NRF_FICR   (&sim_ficr)
#define NRF_UICR   (&sim_uicr)
#define NRF_POWER  (&sim_power)
#define NRF_WDT    ((void *) 0)

#ifndef __INLINE
#define __INLINE inline
#endif
#ifndef __STATIC_INLINE
#define __STATIC_INLINE static inline
#endif

#ifdef __cplusplus
}
#endif

#endif
