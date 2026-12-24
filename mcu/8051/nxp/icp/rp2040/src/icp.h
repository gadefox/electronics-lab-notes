#ifndef ICP_H
#define ICP_H

#include <stdbool.h>
#include <stdint.h>

//------------------------------------------------------------------------------

#define ICP_PAGE_SIZE  64

typedef struct {
  uint8_t mfg;  // 0x15 = Philips/NXP
  uint8_t id1;  // 0xDD
  uint8_t id2;  // device, e.g. 0x0C = P89LPC922
} icp_id_t;

//------------------------------------------------------------------------------

void icp_init(void);   // pins only, target stays powered off
void icp_enter(void);  // power cycle target and enter ICP mode
void icp_exit(void);   // power off target

void icp_read_id(icp_id_t *id);
uint8_t icp_read_config(uint8_t addr);
bool icp_write_config(uint8_t addr, uint8_t val);
bool icp_clear_ccp(void);

void icp_read(uint16_t addr, uint8_t *data, uint len);
bool icp_program_page(uint16_t addr, const uint8_t *data, uint len);

bool icp_erase_page(uint16_t addr);
bool icp_erase_sector(uint16_t addr);
bool icp_erase_chip(void);

bool icp_crc_sector(uint16_t addr, uint32_t *crc);
bool icp_crc_global(uint32_t *crc);

#endif  // ICP_H
