#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "a015an04.pio.h"
#include "a015an04.h"

//------------------------------------------------------------------------------

static inline void gpio_init_output(int pin, bool val) {
  gpio_init(pin);
  gpio_put(pin, val);
  gpio_set_dir(pin, GPIO_OUT);
}

//------------------------------------------------------------------------------
// PIO

#define DCLK_HZ  5670000.0f

#define PIN_DCLK   0
#define PIN_HSYNC  (PIN_DCLK + 1)
#define PIN_VSYNC  2
#define PIN_DATA   3  // D0-5

#define MASK_DCLK   (1u << PIN_DCLK)
#define MASK_HSYNC  (1u << PIN_HSYNC)
#define MASK_VSYNC  (1u << PIN_VSYNC)
#define MASK_DATA   (0x3Fu << PIN_DATA)
#define MASK_ALL    (MASK_DCLK | MASK_HSYNC | MASK_VSYNC | MASK_DATA)

//------------------------------------------------------------------------------

static inline void pio_init(PIO pio, uint sm, uint offset) {
  pio_sm_config c = a015an04_program_get_default_config(offset);
  sm_config_set_out_pins(&c, PIN_DATA, 6);
  sm_config_set_set_pins(&c, PIN_VSYNC, 1);
  sm_config_set_sideset_pins(&c, PIN_DCLK);  // DCLK, HSYNC

  // Shift right (LSB first), autopull every 8 bits. DMA feeds single bytes,
  // so each FIFO word carries one dot (or one line header).
  sm_config_set_out_shift(&c, true, true, 8);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

  float div = (float)clock_get_hz(clk_sys) / (2.0f * DCLK_HZ);
  sm_config_set_clkdiv(&c, div);

  // Hand data + control pins to PIO, make them outputs, idle state:
  // HSYNC and VSYNC high, DCLK and data low.
  pio_gpio_init(pio, PIN_VSYNC);
  for (uint i = 0; i < 2; i++) pio_gpio_init(pio, PIN_DCLK + i);
  for (uint i = 0; i < 6; i++) pio_gpio_init(pio, PIN_DATA + i);

  pio_sm_set_pindirs_with_mask(pio, sm, MASK_ALL, MASK_ALL);
  pio_sm_set_pins_with_mask(pio, sm, MASK_HSYNC | MASK_VSYNC, MASK_ALL);
  pio_sm_init(pio, sm, offset, &c);

  // Preload ISR with 479 (dots per line - 1). `set` is limited to 5 bits, so
  // push the value through the FIFO and move it into ISR via exec'd
  // instructions. The program only does `mov x, isr`, so it stays constant.
  uint idle = pio_encode_sideset(2, 0b10);  // HSYNC=1, DCLK=0

  pio_sm_put_blocking(pio, sm, TFT_W - 1);
  pio_sm_exec(pio, sm, pio_encode_pull(false, false)    | idle);
  pio_sm_exec(pio, sm, pio_encode_mov(pio_isr, pio_osr) | idle);
  pio_sm_exec(pio, sm, pio_encode_out(pio_null, 32)     | idle);
}

//------------------------------------------------------------------------------
// Serial wire

#define PIN_SCL  16
#define PIN_SDA  17
#define PIN_CS   18

//------------------------------------------------------------------------------

static inline void serial_init(void) {
  gpio_init_output(PIN_CS, 1);
  gpio_init_output(PIN_SDA, 0);
  gpio_init_output(PIN_SCL, 0);
}

static inline void serial_write(uint16_t data) {
  gpio_put(PIN_CS, 0);
  sleep_us(1);

  for (int i = 15; i >= 0; i--) {
    gpio_put(PIN_SDA, (data >> i) & 1);
    sleep_us(1);

    gpio_put(PIN_SCL, 1);
    sleep_us(1);
    gpio_put(PIN_SCL, 0);
  }

  sleep_us(1);
  gpio_put(PIN_CS, 1);

  sleep_us(2);  // tW2 (CS high) >= 1 us
}

//------------------------------------------------------------------------------

static inline void serial_reset(void) {
  serial_write(0x0001);  // R0: scan dir (D0=1 up->down, D1=0 left->right)
  serial_write(0x2000);  // R1: UPS051
  serial_write(0x400C);  // R2: normal operating (D2=1), D3=1
  serial_write(0x6000);  // R3: UPS051 timing
  serial_write(0x8006);  // R4: VCOM AC level 5.6V
}

//------------------------------------------------------------------------------
// Stream buffer

#define FRAME_LINES  262
#define V_START      25   // VSYNC line -> first active line (tvbp = 25 tH)
#define VS_LINES     1    // one line carries the VSYNC pulse (2 DCLK wide)

#define STREAM_SIZE  (FRAME_LINES + TFT_H * TFT_W)
#define ROW_STRIDE   (TFT_W + 1)

#define ROW(y)  (&stream_buf[(y) * ROW_STRIDE + 1])

//------------------------------------------------------------------------------

static uint8_t stream_buf[STREAM_SIZE] __attribute__((aligned(4)));
static const uint8_t *stream_ptr = stream_buf;

//------------------------------------------------------------------------------

static void stream_init(void) {
  uint8_t *p = stream_buf;

  for (int i = 0; i < FRAME_LINES; i++) {
    int line = (i + V_START) % FRAME_LINES;
    bool act = i < TFT_H;

    *p++ = (line >= VS_LINES ? 1 : 0) | (act ? 2 : 0);  // bit0 VSYNC, bit1 DATA
    if (act)
      p += TFT_W;
  }
}

//------------------------------------------------------------------------------
// DMA

static int dma_ch_data, dma_ch_ctrl;

//------------------------------------------------------------------------------

static void dma_init(PIO pio, uint sm) {
  dma_ch_data = dma_claim_unused_channel(true);
  dma_ch_ctrl = dma_claim_unused_channel(true);

  // Two channels form an endless loop:
  // data: streams stream_buf -> PIO TX FIFO, one byte per FIFO word, paced
  //   by the PIO TX DREQ. When the whole buffer is sent it triggers the ctrl
  //   channel via chain_to.
  dma_channel_config c = dma_channel_get_default_config(dma_ch_data);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
  channel_config_set_read_increment(&c, true);
  channel_config_set_write_increment(&c, false);
  channel_config_set_dreq(&c, pio_get_dreq(pio, sm, true));
  channel_config_set_chain_to(&c, dma_ch_ctrl);
  dma_channel_configure(dma_ch_data, &c, &pio->txf[sm], stream_buf,
      STREAM_SIZE, false);

  // ctrl: rewrites data's read address back to stream_buf. Writing the
  //   *_trig alias restarts the data channel automatically.
  // Result: the CPU never touches DMA again, one pass = one frame.
  c = dma_channel_get_default_config(dma_ch_ctrl);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, false);
  dma_channel_configure(dma_ch_ctrl, &c,
      &dma_hw->ch[dma_ch_data].al3_read_addr_trig, &stream_ptr, 1, false);

  dma_channel_start(dma_ch_data);
}

//------------------------------------------------------------------------------
// TFT API

void tft_init(void) {
  stream_init();

  // The module has no RESET pin. Start the sync/clock stream first, then
  // configure the panel registers (they are latched at VSYNC).
  uint sm = pio_claim_unused_sm(pio0, true);
  uint offset = pio_add_program(pio0, &a015an04_program);

  pio_init(pio0, sm, offset);
  dma_init(pio0, sm);  // FIFO is prefilled before the SM runs
  pio_sm_set_enabled(pio0, sm, true);

  serial_init();
  serial_reset();
}

void tft_pixel(uint16_t x, uint16_t y, uint32_t rgb) {
  if (x >= TFT_W || y >= TFT_H)
    return;

  int comp = ((y & 1) + x) % 3;  // 0=R 1=G 2=B (delta arrangement)
  ROW(y)[x] = (rgb >> (12 - 6 * comp)) & 0x3F;
}
