#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h" 
#include "a015an04.pio.h"
#include "a015an04.h"

//------------------------------------------------------------------------------

#define PIN_RESET  9

//------------------------------------------------------------------------------

static inline void gpio_init_output(int pin, bool val) {
  gpio_init(pin);
  gpio_put(pin, val);
  gpio_set_dir(pin, GPIO_OUT);
}

//------------------------------------------------------------------------------
// PIO

#define DCLK_HZ  5664000.0f

#define PIN_DATA   0  // D0-5
#define PIN_CTRL   6  // +0 DCLK, +1 HSYNC, +2 VSYNC

#define MASK_DATA   (0x3Fu << PIN_DATA)
#define MASK_DCLK   (1u << (PIN_CTRL + 0))
#define MASK_HSYNC  (1u << (PIN_CTRL + 1))
#define MASK_VSYNC  (1u << (PIN_CTRL + 2))
#define MASK_ALL    (MASK_DATA | MASK_DCLK | MASK_HSYNC | MASK_VSYNC)

//------------------------------------------------------------------------------

static inline void pio_init(PIO pio, uint sm, uint offset) {
  pio_sm_config c = a015an04_program_get_default_config(offset);
  sm_config_set_out_pins(&c, PIN_DATA, 6);
  sm_config_set_sideset_pins(&c, PIN_CTRL);     // DCLK, HSYNC
  sm_config_set_set_pins(&c, PIN_CTRL + 2, 1);  // VSYNC

  // Shift right (LSB first), autopull every 6 bits. DMA feeds single bytes,
  // so each FIFO word carries one dot (or one line header).
  sm_config_set_out_shift(&c, true, true, 6);
  sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

  float div = (float)clock_get_hz(clk_sys) / (2.0f * DCLK_HZ);
  sm_config_set_clkdiv(&c, div);

  // Hand data + control pins to PIO, make them outputs, idle state:
  // HSYNC and VSYNC high, DCLK and data low.
  for (uint i = 0; i < 6; i++) pio_gpio_init(pio, PIN_DATA + i);
  for (uint i = 0; i < 3; i++) pio_gpio_init(pio, PIN_CTRL + i);

  pio_sm_set_pindirs_with_mask(pio, sm, MASK_ALL, MASK_ALL);
  pio_sm_set_pins_with_mask(pio, sm, MASK_HSYNC | MASK_VSYNC, MASK_ALL);
  pio_sm_init(pio, sm, offset, &c);

  // Preload ISR with 279 (dots per line - 1). `set` is limited to 5 bits, so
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

#define PIN_CS   10
#define PIN_SDA  11
#define PIN_SCL  12

//------------------------------------------------------------------------------

static inline void serial_write(uint16_t w) {
  gpio_put(PIN_CS, 0);
  sleep_us(1);

  for (int i = 15; i >= 0; i--) {
    gpio_put(PIN_SCL, 0);
    gpio_put(PIN_SDA, (w >> i) & 1);
    sleep_us(1);
    gpio_put(PIN_SCL, 1);
    sleep_us(1);
  }

  gpio_put(PIN_SCL, 0);
  sleep_us(1);
  gpio_put(PIN_CS, 1);
  sleep_us(2);
}

static inline void serial_init(void) {
  gpio_init_output(PIN_CS, 1);
  gpio_init_output(PIN_SDA, 0);
  gpio_init_output(PIN_SCL, 0);
}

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
#define V_START      25
#define VS_LINES     3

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

static const uint8_t expand6[16] = {  // (v << 2) | (v >> 2)
  0x00, 0x04, 0x08, 0x0C, 0x11, 0x15, 0x19, 0x1D,
  0x22, 0x26, 0x2A, 0x2E, 0x33, 0x37, 0x3B, 0x3F
};

//------------------------------------------------------------------------------

void tft_init(void) {
  stream_init();
  serial_init();

  // Hardware reset pulse, then configure the panel registers.
  gpio_init_output(PIN_RESET, 0);
  sleep_ms(10);
  gpio_put(PIN_RESET, 1);
  sleep_ms(10);
  serial_reset();

  // PIO & DMA
  uint sm = pio_claim_unused_sm(pio0, true);
  uint offset = pio_add_program(pio0, &a015an04_program);

  pio_init(pio0, sm, offset);
  dma_init(pio0, sm);  // FIFO is prefilled before the SM runs
  pio_sm_set_enabled(pio0, sm, true);
}

void tft_pixel(int x, int y, uint16_t rgb444) {
  if ((unsigned)x >= TFT_W || (unsigned)y >= TFT_H)
    return;

  int comp = ((y & 1) + x) % 3;  // 0=R 1=G 2=B
  uint8_t v = comp == 0 ? (rgb444 >> 8) & 0xF
            : comp == 1 ? (rgb444 >> 4) & 0xF
                        :  rgb444       & 0xF;
  ROW(y)[x] = expand6[v];
}
