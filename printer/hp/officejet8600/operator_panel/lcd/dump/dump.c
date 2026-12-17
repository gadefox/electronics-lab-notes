/*
 * LCD register reader for STM8S103K3, 3-wire bit-bang: nCS=PC1, CLK=PD4, DATA=PD5.
 * Build: sdcc -mstm8 --std-c99 lcd_read.c -o lcd_read.ihx
 * Results are left in RAM, read them over SWIM.
 */
#include <stdint.h>

#define REG8(a)   (*(volatile uint8_t *)(a))

#define PA_ODR     REG8(0x5000)
#define PA_DDR     REG8(0x5002)
#define PA_CR1     REG8(0x5003)
#define PB_ODR     REG8(0x5005)
#define PB_DDR     REG8(0x5007)
#define PB_CR1     REG8(0x5008)
#define PC_ODR     REG8(0x500A)
#define PC_DDR     REG8(0x500C)
#define PC_CR1     REG8(0x500D)
#define PD_ODR     REG8(0x500F)
#define PD_IDR     REG8(0x5010)
#define PD_DDR     REG8(0x5011)
#define PD_CR1     REG8(0x5012)
#define PE_DDR     REG8(0x5016)
#define PE_CR1     REG8(0x5017)
#define PF_DDR     REG8(0x501B)
#define PF_CR1     REG8(0x501C)
#define CLK_CKDIVR REG8(0x50C6)

#define CS_PIN    0x02  /* PC1 */
#define CLK_PIN   0x10  /* PD4 */
#define DATA_PIN  0x20  /* PD5 */

/* RAM layout of results */
#define RES   ((volatile uint8_t *)0x0100)  /* 0: 0xA5 when done */
#define DUMP  ((volatile uint8_t *)0x0200)  /* 128 registers, index = register number */

/* Address byte: bit7 = A6, bit6 = R/W (1 = read), bits5..0 = A5..A0 */
#define LCD_RW  0x40

static void half_bit(void) {
  for (volatile uint8_t i = 0; i < 8; i++) { }
}

static void delay_ms(uint16_t ms) {
  while (ms--) {
    for (volatile uint16_t i = 0; i < 1000; i++)
      ;  /* roughly 1 ms at 16 MHz */
  }
}

static void cs_begin(void) {
  PD_ODR |= CLK_PIN;           /* clock idles high */
  PC_ODR &= (uint8_t)~CS_PIN;
  half_bit();
}

static void cs_end(void) {
  PC_ODR |= CS_PIN;
  PD_ODR |= CLK_PIN | DATA_PIN;
  half_bit();
}

/* MSB first, panel samples on the rising edge */
static void shift_out(uint8_t b) {
  for (uint8_t mask = 0x80; mask; mask >>= 1) {
    PD_ODR &= (uint8_t)~CLK_PIN;
    if (b & mask)
      PD_ODR |= DATA_PIN;
    else
      PD_ODR &= (uint8_t)~DATA_PIN;

    half_bit();
    PD_ODR |= CLK_PIN;
    half_bit();
  }
}

static uint8_t shift_in(void) {
  uint8_t b = 0;

  for (uint8_t i = 0; i < 8; i++) {
    PD_ODR &= (uint8_t)~CLK_PIN;
    half_bit();
    PD_ODR |= CLK_PIN;
    b <<= 1;
    if (PD_IDR & DATA_PIN)
      b |= 1;
    half_bit();
  }
  return b;
}

static uint8_t lcd_read(uint8_t reg) {
  uint8_t addr = (uint8_t)((reg & 0x40) << 1) | LCD_RW | (reg & 0x3F);
  uint8_t v;

  cs_begin();
  shift_out(addr);
  PD_DDR &= (uint8_t)~DATA_PIN;    /* release DATA: input with pull-up */
  v = shift_in();
  PC_ODR |= CS_PIN;
  PD_DDR |= DATA_PIN;              /* back to push-pull output */
  cs_end();
  return v;
}

static void gpio_init(void) {
  /* same levels and directions as the original FW */
  PA_ODR = 0x00; PA_DDR = 0x0E; PA_CR1 = 0x0E;
  PB_ODR = 0x3C; PB_DDR = 0xFC; PB_CR1 = 0xC8;
  PC_ODR = 0x12; PC_DDR |= CS_PIN; PC_CR1 |= CS_PIN;
  PD_ODR = 0x30; PD_DDR = 0xFC; PD_CR1 = 0xF8;
  PE_DDR = 0x20; PE_CR1 = 0x20;
  PF_DDR = 0x10; PF_CR1 = 0x10;
}

void main(void) {
  CLK_CKDIVR = 0;                  /* 16 MHz HSI */
  gpio_init();
  delay_ms(100);

  RES[0] = 0;

  for (uint8_t r = 0; r < 128; r++)
    DUMP[r] = lcd_read(r);

  RES[0] = 0xA5;
  for (;;)
    ; /* nop */
}
