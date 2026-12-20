/* LDFU simulator: pstorage types. Radio DFU writes through the NVMC
 * (is_ota() is false), pstorage only registers. */
#ifndef SIM_PSTORAGE_H
#define SIM_PSTORAGE_H

#include <stdint.h>

#define PSTORAGE_STORE_OP_CODE  0x01
#define PSTORAGE_LOAD_OP_CODE   0x02
#define PSTORAGE_CLEAR_OP_CODE  0x03
#define PSTORAGE_UPDATE_OP_CODE 0x04

typedef struct { uint32_t module_id; uint32_t block_id; } pstorage_handle_t;

typedef void (*pstorage_ntf_cb_t)(pstorage_handle_t *p_handle, uint8_t op_code, uint32_t result,
                                  uint8_t *p_data, uint32_t data_len);

typedef struct { pstorage_ntf_cb_t cb; uint32_t block_size; uint32_t block_count; } pstorage_module_param_t;

extern uint8_t  *dfu_page_erased;
extern uint32_t  dfu_image_page_count;
extern uint32_t  dfu_base_address;

uint32_t pstorage_init(void);
uint32_t pstorage_register(pstorage_module_param_t *p_module_param, pstorage_handle_t *p_block_id);
uint32_t pstorage_clear(pstorage_handle_t *p_base_id, uint32_t size);
uint32_t pstorage_store(pstorage_handle_t *p_dest, uint8_t *p_src, uint32_t size, uint32_t offset);

#endif
