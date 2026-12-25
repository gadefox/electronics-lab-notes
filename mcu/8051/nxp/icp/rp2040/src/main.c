#include <stdio.h>
#include <string.h>
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"
#include "icp.h"

//------------------------------------------------------------------------------
// Dump P89LPC933 sector 0 using a helper running from sector 1
 
#define PIN_RX   ICP_PDA
#define UART_ID  uart0
#define BAUD     57600
 
#define FLASH_SIZE  4096
#define PROG_ADDR   0x0400
 
static uint8_t flash[FLASH_SIZE];
static const uint8_t prog[] = {
  0x7F, 0x00,        //       mov  r7, #0       ; ~35 ms start delay
  0x7E, 0x00,        // d1:   mov  r6, #0
  0xDE, 0xFE,        //       djnz r6, $
  0xDF, 0xFA,        //       djnz r7, d1
  0x53, 0x84, 0xEF,  //       anl  P0M1, #0xEF  ; P0.4 (PDA) push-pull
  0x43, 0x85, 0x10,  //       orl  P0M2, #0x10
  0x75, 0x89, 0x02,  //       mov  TMOD, #0x02  ; timer 0, auto reload
  0x75, 0x8C, 0xC0,  //       mov  TH0, #0xC0   ; 64 PCLK = 57600 Bd
  0x75, 0x8A, 0xC0,  //       mov  TL0, #0xC0
  0xD2, 0x8C,        //       setb TR0
  0x90, 0x00, 0x00,  //       mov  dptr, #0
  0xE4,              // next: clr  a
  0x93,              //       movc a, @a+dptr
  0xC3,              //       clr  c            ; start bit
  0x7D, 0x0A,        //       mov  r5, #10
  0x30, 0x8D, 0xFD,  // bit:  jnb  TF0, $
  0xC2, 0x8D,        //       clr  TF0
  0x92, 0x84,        //       mov  P0.4, c
  0xD3,              //       setb c            ; becomes the stop bit
  0x13,              //       rrc  a
  0xDD, 0xF5,        //       djnz r5, bit
  0xA3,              //       inc  dptr
  0xE5, 0x83,        //       mov  a, DPH
  0xB4, 0x10, 0xEA,  //       cjne a, #0x10, next
  0x80, 0xFE         //       sjmp $
};

//------------------------------------------------------------------------------
// Output

static inline void print_info(void) {
  uint8_t mfg = icp_read_config(CFG_MFG_ID);
  uint8_t id1 = icp_read_config(CFG_ID1);
  uint8_t id2 = icp_read_config(CFG_ID2);
  printf("id: %02X %02X %02X\n", mfg, id1, id2);

  printf("UCFG1: %02X\n", icp_read_config(CFG_UCFG1));
  printf("UCFG2: %02X\n", icp_read_config(CFG_UCFG2));
  for (int i = 0; i < 4; i++) {
    uint32_t crc;
    icp_crc_sector(i * ICP_SECTOR_SIZE, &crc);

    uint32_t sec = icp_read_config(i + CFG_SEC0);
    printf("SEC%d: %02X, crc: %08lX\n", i, sec, crc);
  }

  printf("vector: %02X\n", icp_read_config(CFG_VECTOR));
  printf("status: %02X\n", icp_read_config(CFG_STATUS));

  uint32_t gcrc;
  if (icp_crc_global(&gcrc))
    printf("crc: %08lX\n", (unsigned long)gcrc);
  else
    printf("crc: timeout\n");
}

//------------------------------------------------------------------------------
// Intel HEX

#define HEX_LINE  16

static void print_hex(const uint8_t *data, size_t len) {
  for (size_t addr = 0; addr < len; addr += HEX_LINE) {
    uint8_t sum = HEX_LINE + (addr >> 8) + (addr & 0xFF);

    printf(":%02X%04X00", HEX_LINE, addr);
    for (size_t i = 0; i < HEX_LINE; i++) {
      printf("%02X", data[addr + i]);
      sum += data[addr + i];
    }
    printf("%02X\n", (uint8_t)-sum);
  }

  printf(":00000001FF\n");
}

//------------------------------------------------------------------------------
// Steps
 
// sector 1 must be empty (or hold the helper from an interrupted run)
static uint32_t dumper_crc(void) {
  static uint8_t image[ICP_SECTOR_SIZE];

  memcpy(image, prog, sizeof(prog));
  return icp_crc_buf(image, ICP_SECTOR_SIZE);
}

// sector 1 must be empty (or hold the helper from an interrupted run)
static bool dumper_check(void) {
  icp_enter();

  uint32_t crc = 0;
  bool ok = icp_crc_sector(PROG_ADDR, &crc);
  ok &= (crc == 0 || crc == dumper_crc());

  icp_exit();
  return ok;
}
 
static bool dumper_install(void) {
  icp_enter();

  bool status = icp_program_page(PROG_ADDR, prog, sizeof(prog));
  uint8_t fmcon = icp_status();  // error bits of the program operation

  // was the helper really written?
  uint32_t crc = 0;
  bool got = icp_crc_sector(PROG_ADDR, &crc);

  printf("status: %d fmcon: %02X crc read: %d\n", status, fmcon, got);
  printf("stub crc: %08lX expected: %08lX\n",
         (unsigned long)crc, (unsigned long)dumper_crc());

  bool ok = status && got && crc == dumper_crc();
  ok &= icp_write_config(CFG_VECTOR, PROG_ADDR >> 8);
  ok &= icp_write_config(CFG_STATUS, 0x01);  // boot from vector
  ok &= icp_read_config(CFG_VECTOR) == (PROG_ADDR >> 8);
  ok &= icp_read_config(CFG_STATUS) == 0x01;

  icp_exit();
  return ok;
}

static uint dumper_receive(void) {
  uint len = 0;

  icp_exit();
  sleep_ms(100);                   // let target VDD capacitors discharge
  gpio_set_dir(ICP_PDA, GPIO_IN);  // the target drives PDA
  icp_run();
  sleep_ms(10);

  uart_init(UART_ID, BAUD);
  gpio_set_function(PIN_RX, GPIO_FUNC_UART);
  while (uart_is_readable(UART_ID))
    uart_getc(UART_ID);

  while (len < FLASH_SIZE && uart_is_readable_within_us(UART_ID, 500000))
    flash[len++] = uart_getc(UART_ID);

  uart_deinit(UART_ID);
  icp_init();  // PDA back to GPIO, target off
  return len;
}

// back to the original state
static void dumper_remove(uint8_t vector, uint8_t status) {
  icp_enter();
  icp_write_config(CFG_STATUS, status);
  icp_write_config(CFG_VECTOR, vector);
  icp_erase_page(PROG_ADDR);

  uint32_t crc0 = 0;
  icp_crc_sector(0, &crc0);

  uint32_t crc1 = 0;
  icp_crc_sector(PROG_ADDR, &crc1);

  printf("restored: vector %02X status %02X\n",
         icp_read_config(CFG_VECTOR), icp_read_config(CFG_STATUS));
  printf("sector 0: %08lX sector 1: %08lX\n",
         (unsigned long)crc0, (unsigned long)crc1);
  icp_exit();
}

static void dumper(void) {
  printf("press any key to dump\n");
  getchar();

  // original values of this chip
  const uint8_t vector = 0x0F, status = 0x00;
  uint32_t crc0;

  if (!dumper_check()) {
    printf("sector 1 not empty or no target\n");
    return;
  }

  if (!dumper_install()) {
    printf("install failed\n");
    dumper_remove(vector, status);
    return;
  }

  uint len = dumper_receive();
  printf("received %u bytes\n", len);

  if (len == FLASH_SIZE) {
    print_hex(flash, ICP_SECTOR_SIZE);

    icp_enter();

    bool ok = icp_crc_sector(0, &crc0);
    ok &= (crc0 == icp_crc_buf(flash, ICP_SECTOR_SIZE));

    icp_exit();
    printf("sector 0 verify: %s\n", ok ? "OK" : "MISMATCH");
  }

  dumper_remove(vector, status);
}

//------------------------------------------------------------------------------
// Main

int main(void) {
  stdio_init_all();

  while (!stdio_usb_connected())
    sleep_ms(100);

  icp_init();
  icp_enter();
  print_info();
  icp_exit();

  dumper();
  while (true);
}
