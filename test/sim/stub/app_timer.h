/* LDFU simulator: app_timer driven by the simulated bootloader clock
 * (bl_unit.c). Ticks are milliseconds. */
#ifndef SIM_APP_TIMER_H
#define SIM_APP_TIMER_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*app_timer_timeout_handler_t)(void *p_context);

typedef enum { APP_TIMER_MODE_SINGLE_SHOT, APP_TIMER_MODE_REPEATED } app_timer_mode_t;

typedef struct
{
  app_timer_timeout_handler_t handler;
  app_timer_mode_t            mode;
  bool                        running;
  uint32_t                    period_ms;
  uint64_t                    next_us;
} sim_timer_t;

typedef sim_timer_t *app_timer_id_t;

#define APP_TIMER_DEF(id)  static sim_timer_t id##_data; static app_timer_id_t const id = &id##_data
#define APP_TIMER_TICKS(ms) ((uint32_t)(ms))

uint32_t app_timer_create(app_timer_id_t const *p_id, app_timer_mode_t mode, app_timer_timeout_handler_t handler);
uint32_t app_timer_start(app_timer_id_t id, uint32_t ticks, void *p_context);
uint32_t app_timer_stop(app_timer_id_t id);

#endif
