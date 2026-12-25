#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "icp.h"

//------------------------------------------------------------------------------
// Pins

#define PIN_PCL  16
#define PIN_PDA  17
#define PIN_RST  18
#define PIN_VCC  27  // high-side switch (P-MOSFET / PNP), active low

//------------------------------------------------------------------------------
// Opcodes

#define WR_FMDATA_I   0x04
#define RD_FMDATA_I   0x05
#define WR_FMADRL     0x08
#define WR_FMADRH     0x0A
#define WR_FMDATA     0x0C
#define RD_FMDATA     0x0D
#define WR_FMCON      0x0E
#define RD_FMCON      0x0F

// FMCON commands
#define CMD_LOAD   0x00
#define CMD_CRC_S  0x19
#define CMD_CRC_G  0x1A
#define CMD_PROG   0x48
#define CMD_CCP    0x67
#define CMD_CONF   0x6C
#define CMD_ERS_P  0x70
#define CMD_ERS_S  0x71
#define CMD_ERS_G  0x72

#define CCP_KEY     0x96

//------------------------------------------------------------------------------
// Wire level, LSB first

static inline void gpio_init_output(uint pin, bool val) {
  gpio_init(pin);
  gpio_put(pin, val);
  gpio_set_dir(pin, GPIO_OUT);
}

static inline void shift_out(uint8_t data) {
  for (int i = 0; i < 8; i++) {
    gpio_put(PIN_PCL, 0);
    gpio_put(PIN_PDA, (data >> i) & 1);
    sleep_us(1);
    gpio_put(PIN_PCL, 1);
    sleep_us(1);
  }
  gpio_put(PIN_PDA, 1);
}

static inline uint8_t shift_in(void) {
  uint8_t data = 0;

  gpio_put(PIN_PCL, 0);
  gpio_set_dir(PIN_PDA, GPIO_IN);

  for (int i = 0; i < 8; i++) {
    sleep_us(1);
    gpio_put(PIN_PCL, 1);
    sleep_us(1);
    data |= (uint8_t)gpio_get(PIN_PDA) << i;
    gpio_put(PIN_PCL, 0);
  }

  gpio_put(PIN_PDA, 1);
  gpio_set_dir(PIN_PDA, GPIO_OUT);
  return data;
}

//------------------------------------------------------------------------------
// Register access

static inline void reg_write(uint8_t op, uint8_t val) {
  shift_out(op);
  shift_out(val);
}

static inline uint8_t reg_read(uint8_t op) {
  shift_out(op);
  return shift_in();
}

static inline void set_address(uint16_t addr) {
  reg_write(WR_FMADRL, addr & 0xFF);
  reg_write(WR_FMADRH, addr >> 8);
}

// false = timeout (no target: PDA pull-up reads 0xFF, so busy stays set)
static bool wait_ready(void) {
  absolute_time_t end = make_timeout_time_ms(500);

  do {
    uint8_t status = reg_read(RD_FMCON);
    if (!(status & FMCON_BUSY))
      return !(status & FMCON_ERR);
  } while (!time_reached(end));

  return false;
}

// FMCON: bit 7 busy, bits 3..0 = HVA, HVE, SV, OI
uint8_t icp_status(void) {
  return reg_read(RD_FMCON);
}

//------------------------------------------------------------------------------
// Power and mode entry

void icp_init(void) {
  gpio_init_output(PIN_VCC, 1);  // off
  gpio_init_output(PIN_RST, 0);
  gpio_init_output(PIN_PCL, 0);
  gpio_init_output(PIN_PDA, 0);
  gpio_pull_up(PIN_PDA);
}

void icp_exit(void) {
  // all signals low, so the target is not back-powered through its pins
  gpio_put(PIN_RST, 0);
  gpio_put(PIN_PCL, 0);
  gpio_put(PIN_PDA, 0);
  gpio_put(PIN_VCC, 1);
}

void icp_enter(void) {
  icp_exit();
  sleep_ms(100);  // let target VDD capacitors discharge

  gpio_put(PIN_VCC, 0);  // power on with RST held low
  sleep_ms(5);

  for (int i = 0; i < 7; i++) {
    gpio_put(PIN_RST, 1);
    sleep_us(10);
    gpio_put(PIN_RST, 0);
    sleep_us(10);
  }

  gpio_put(PIN_RST, 1);
  gpio_put(PIN_PCL, 1);
  gpio_put(PIN_PDA, 1);
  sleep_ms(1);
}

void icp_run(void) {
  icp_exit();
  sleep_ms(100);  // let target VDD capacitors discharge
  gpio_set_dir(PIN_PDA, GPIO_IN);  // the target drives PDA
  gpio_put(PIN_VCC, 0);
  gpio_put(PIN_RST, 1);  // RST low at power-up would hold the target in reset
}

//------------------------------------------------------------------------------
// Configuration space

uint8_t icp_read_config(uint8_t addr) {
  reg_write(WR_FMCON, CMD_CONF);
  reg_write(WR_FMADRL, addr);
  return reg_read(RD_FMDATA);
}

bool icp_write_config(uint8_t addr, uint8_t val) {
  reg_write(WR_FMCON, CMD_CONF);
  reg_write(WR_FMADRL, addr);
  reg_write(WR_FMDATA, val);
  return wait_ready();
}

bool icp_clear_ccp(void) {
  reg_write(WR_FMCON, CMD_CCP);
  reg_write(WR_FMDATA, CCP_KEY);
  return wait_ready();
}

//------------------------------------------------------------------------------
// Code flash

// data must not cross a page boundary
bool icp_program_page(uint16_t addr, const uint8_t *data, uint len) {
  if (len == 0 || (addr % ICP_PAGE_SIZE) + len > ICP_PAGE_SIZE)
    return false;

  set_address(addr);
  reg_write(WR_FMCON, CMD_LOAD);  // clear page register

  for (uint i = 0; i < len; i++)
    reg_write(WR_FMDATA_I, data[i]);

  set_address(addr);  // auto-increment may have left the page
  reg_write(WR_FMCON, CMD_PROG);
  return wait_ready();
}

//------------------------------------------------------------------------------
// Erase

bool icp_erase_page(uint16_t addr) {
  set_address(addr);
  reg_write(WR_FMCON, CMD_ERS_P);
  return wait_ready();
}

bool icp_erase_sector(uint16_t addr) {
  reg_write(WR_FMADRH, addr >> 8);
  reg_write(WR_FMCON, CMD_ERS_S);
  return wait_ready();
}

bool icp_erase_chip(void) {
  reg_write(WR_FMCON, CMD_ERS_G);

  // silicon workaround: without dummy reads it stays busy forever
  absolute_time_t end = make_timeout_time_us(10000);
  do {
    reg_read(RD_FMDATA_I);
  } while (!time_reached(end));

  return wait_ready();
}

//------------------------------------------------------------------------------
// CRC

#define CRC_POLY  0x00400007u

// same CRC as the chip computes, used for verify
static inline uint32_t crc_byte(uint32_t crc, uint8_t data) {
  static const uint8_t tap_bit[8] = { 0, 3, 5, 8, 10, 13, 16, 18 };

  uint32_t msb = crc >> 31;
  uint32_t tap = 0;

  for (int i = 0; i < 8; i++)
    tap |= (uint32_t)((data >> i) & 1) << tap_bit[i];

  crc = (crc << 1) ^ tap;
  if (msb)
    crc ^= CRC_POLY;
  return crc;
}

uint32_t icp_crc_buf(const uint8_t *data, size_t len) {
  uint32_t crc = 0;

  for (uint i = 0; i < len; i++)
    crc = crc_byte(crc, data[i]);
  return crc;
}

static bool read_crc(uint8_t cmd, uint32_t *crc) {
  reg_write(WR_FMCON, cmd);
  if (!wait_ready())
    return false;

  uint32_t val = 0;
  for (int i = 0; i < 4; i++)
    val |= (uint32_t)reg_read(RD_FMDATA_I) << (8 * i);

  *crc = val;
  return true;
}

bool icp_crc_sector(uint16_t addr, uint32_t *crc) {
  reg_write(WR_FMADRH, addr >> 8);
  return read_crc(CMD_CRC_S, crc);
}

bool icp_crc_global(uint32_t *crc) {
  return read_crc(CMD_CRC_G, crc);
}
