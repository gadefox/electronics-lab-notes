#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "ew50669fcwu.pio.h"
#include "ew50669fcwu.h"

//------------------------------------------------------------------------------
// Pins

#define DCLK_HZ  1440000.0f

#define PIN_DCLK   0
#define PIN_HSYNC  (PIN_DCLK + 1)
#define PIN_VSYNC  2   // VSYNC
#define PIN_DATA   3   // D0-D3
#define PIN_EN     7   // H = display on, L = display off

#define MASK_DCLK   (1u << PIN_DCLK)
#define MASK_HSYNC  (1u << PIN_HSYNC)
#define MASK_VSYNC  (1u << PIN_VSYNC)
#define MASK_DATA   (0xFu << PIN_DATA)
#define MASK_ALL    (MASK_DCLK | MASK_HSYNC | MASK_VSYNC | MASK_DATA)

//------------------------------------------------------------------------------
// Frame buffer

#define FB_WORDS  (TFT_W * TFT_H / 32)

static uint32_t fb[FB_WORDS] __attribute__((aligned(4)));
static const uint32_t *fb_ptr = fb;

//------------------------------------------------------------------------------
// PIO

static void pio_init(PIO pio, uint sm, uint offset) {
  pio_sm_config c = ew50669fcwu_program_get_default_config(offset);
  sm_config_set_out_pins(&c, PIN_DATA, 4);
  sm_config_set_set_pins(&c, PIN_VSYNC, 1);
  sm_config_set_sideset_pins(&c, PIN_DCLK);

  // Shift right (LSB first), autopull every 32 bits.
  sm_config_set_out_shift(&c, true, true, 32);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

  float div = (float)clock_get_hz(clk_sys) / (2.0f * DCLK_HZ);
  sm_config_set_clkdiv(&c, div);

  pio_gpio_init(pio, PIN_VSYNC);
  for (uint i = 0; i < 2; i++) pio_gpio_init(pio, PIN_DCLK + i);
  for (uint i = 0; i < 4; i++) pio_gpio_init(pio, PIN_DATA + i);

  // Idle: everything low (no spurious falling edge on CL1/DCLK).
  pio_sm_set_pindirs_with_mask(pio, sm, MASK_ALL, MASK_ALL);
  pio_sm_set_pins_with_mask(pio, sm, 0, MASK_ALL);
  pio_sm_init(pio, sm, offset, &c);

  // Preload ISR with 239 (lines per frame - 1). `set` is limited to 5 bits, so
  // push the value through the FIFO and move it into ISR via exec'd
  // instructions. The program only does `mov y, isr`, so it stays constant.
  pio_sm_put_blocking(pio, sm, TFT_H - 1);
  pio_sm_exec(pio, sm, pio_encode_pull(false, false));
  pio_sm_exec(pio, sm, pio_encode_mov(pio_isr, pio_osr));
  pio_sm_exec(pio, sm, pio_encode_out(pio_null, 32));  // empty OSR -> autopull

  // x = group loop counter for the first line (reloaded by the program later).
  pio_sm_exec(pio, sm, pio_encode_set(pio_x, 18));
}

//------------------------------------------------------------------------------
// DMA

static int dma_ch_data, dma_ch_ctrl;

static void dma_init(PIO pio, uint sm) {
  dma_ch_data = dma_claim_unused_channel(true);
  dma_ch_ctrl = dma_claim_unused_channel(true);

  // Two channels form an endless loop:
  // data: streams fb -> PIO TX FIFO, 32 bits per word, paced by the PIO TX
  //   DREQ. When the whole buffer is sent it triggers the ctrl channel.
  dma_channel_config c = dma_channel_get_default_config(dma_ch_data);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, true);
  channel_config_set_write_increment(&c, false);
  channel_config_set_dreq(&c, pio_get_dreq(pio, sm, true));
  channel_config_set_chain_to(&c, dma_ch_ctrl);
  dma_channel_configure(dma_ch_data, &c, &pio->txf[sm], fb, FB_WORDS, false);

  // ctrl: rewrites data's read address back to fb. Writing the *_trig alias
  //   restarts the data channel automatically (one pass = one frame).
  c = dma_channel_get_default_config(dma_ch_ctrl);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, false);
  dma_channel_configure(dma_ch_ctrl, &c,
      &dma_hw->ch[dma_ch_data].al3_read_addr_trig, &fb_ptr, 1, false);

  dma_channel_start(dma_ch_data);
}

//------------------------------------------------------------------------------
// API

void tft_init(void) {
  gpio_init(PIN_EN);
  gpio_put(PIN_EN, 0);
  gpio_set_dir(PIN_EN, GPIO_OUT);

  uint sm = pio_claim_unused_sm(pio0, true);
  uint offset = pio_add_program(pio0, &ew50669fcwu_program);

  pio_init(pio0, sm, offset);
  dma_init(pio0, sm);  // FIFO is prefilled before the SM runs
  pio_sm_set_enabled(pio0, sm, true);

  sleep_ms(20);  // EN may go high >= 20 ms after the signals are valid
}

void tft_on(void)  { gpio_put(PIN_EN, 1); }
void tft_off(void) { gpio_put(PIN_EN, 0); }

void tft_pixel(uint16_t x, uint16_t y, bool on) {
  if (x >= TFT_W || y >= TFT_H)
    return;

  uint32_t idx = (uint32_t)y * (TFT_W / 32) + (x >> 5);
  uint32_t mask = 1u << (x & 31);

  if (on)
    fb[idx] |= mask;
  else
    fb[idx] &= ~mask;
}

void tft_clear(bool on) {
  memset(fb, on ? 0xFF : 0x00, sizeof(fb));
}
