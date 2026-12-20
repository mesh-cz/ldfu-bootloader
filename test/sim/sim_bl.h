/* LDFU simulator: the repeater side as the world drives it (bl_unit.c). */
#ifndef SIM_BL_H
#define SIM_BL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SIM_BL_OFF, SIM_BL_DFU, SIM_BL_APP };

extern int      sim_bl_mode;      // SIM_BL_*
extern bool     sim_bl_buttons;   // DFU + FRESET held at the next start
extern uint32_t sim_bl_freq;      // frequency the radio was set up on

int  sim_bl_boot(void);           // a start after any reset; -1: cut short (power cut, chip reset)
int  sim_bl_step(void);           // one pass of the DFU main loop; 1: main.c resets now; -1: cut short
void sim_bl_unwind(void);         // leaves sim_bl_boot / sim_bl_step at once (no return)

int      sim_bl_state(void);      // S_IDLE .. S_FAILED of ldfu_transport.c
uint32_t sim_bl_target_id(void);
bool     sim_bl_token_required(void);
uint32_t sim_bl_freq_hz(void);
uint32_t sim_bl_base(void);
bool     sim_bl_record_present(void);
uint32_t sim_bl_stage_addr(void);
int      sim_bl_protocol(void);   // LDFU protocol of the transport under test: 2, or 1 (SIM_BL_V1)

bool     bootloader_app_is_valid(void);
uint16_t crc16_compute(uint8_t const *p_data, uint32_t size, uint16_t const *p_crc);

#ifdef __cplusplus
}
#endif

#endif
