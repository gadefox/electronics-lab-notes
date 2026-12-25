#ifndef ICP_H
#define ICP_H

#include <stdbool.h>
#include <stdint.h>

//------------------------------------------------------------------------------
// Pins

#define ICP_PCL  16
#define ICP_PDA  17
#define ICP_RST  18
#define ICP_VCC  27  // high-side switch (P-MOSFET / PNP), active low

//------------------------------------------------------------------------------
// Configuration space addresses

#define CFG_UCFG1    0x00  // watchdog, reset pin, brownout, oscillator
#define CFG_UCFG2    0x01
#define CFG_VECTOR   0x02  // high byte of the boot address
#define CFG_STATUS   0x03  // bit 0: boot from vector

#define CFG_SEC0     0x08  // sector security bytes
#define CFG_SEC1     0x09
#define CFG_SEC2     0x0A
#define CFG_SEC3     0x0B
#define CFG_SEC4     0x0C  // SEC4-SEC7: unused on P89LPC933
#define CFG_SEC5     0x0D
#define CFG_SEC6     0x0E
#define CFG_SEC7     0x0F

#define CFG_MFG_ID   0x10  // read only
#define CFG_ID1      0x11
#define CFG_ID2      0x12

#define FMCON_OI    0x01  // operation interrupted
#define FMCON_SV    0x02  // security violation
#define FMCON_HVE   0x04  // high voltage error
#define FMCON_HVA   0x08  // high voltage abort (Vdd brownout)
#define FMCON_BUSY  0x80
#define FMCON_ERR   (FMCON_HVA | FMCON_HVE | FMCON_SV | FMCON_OI)

//------------------------------------------------------------------------------

#define ICP_PAGE_SIZE    64
#define ICP_SECTOR_SIZE  1024

void icp_init(void);   // pins only, target stays powered off
void icp_enter(void);  // power cycle target and enter ICP mode
void icp_exit(void);   // power off target
void icp_run(void);    // power on the target without entering ICP
uint8_t icp_status(void);

uint8_t icp_read_config(uint8_t addr);
bool icp_write_config(uint8_t addr, uint8_t val);
bool icp_clear_ccp(void);

bool icp_program_page(uint16_t addr, const uint8_t *data, uint len);

bool icp_erase_page(uint16_t addr);
bool icp_erase_sector(uint16_t addr);
bool icp_erase_chip(void);

bool icp_crc_sector(uint16_t addr, uint32_t *crc);
bool icp_crc_global(uint32_t *crc);

uint32_t icp_crc_buf(const uint8_t *data, size_t len);

#endif  // ICP_H
