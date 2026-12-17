#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "a025cn05.pio.h"
#include "a025cn05.h"

//------------------------------------------------------------------------------

static inline void gpio_init_output(int pin, bool val) {
  gpio_init(pin);
  gpio_put(pin, val);
  gpio_set_dir(pin, GPIO_OUT);
}

//------------------------------------------------------------------------------
// PIO

#define DCLK_HZ  9700000.0f

#define PIN_DCLK   0
#define PIN_HSYNC  (PIN_DCLK + 1)
#define PIN_VSYNC  2
#define PIN_DATA   3  // D0-7

#define MASK_DCLK   (1u << PIN_DCLK)
#define MASK_HSYNC  (1u << PIN_HSYNC)
#define MASK_VSYNC  (1u << PIN_VSYNC)
#define MASK_DATA   (0xFFu << PIN_DATA)
#define MASK_ALL    (MASK_DCLK | MASK_HSYNC | MASK_VSYNC | MASK_DATA)

//------------------------------------------------------------------------------

static inline void pio_init(PIO pio, uint sm, uint offset) {
  pio_sm_config c = a025cn05_program_get_default_config(offset);
  sm_config_set_out_pins(&c, PIN_DATA, 8);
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
  for (uint i = 0; i < 8; i++) pio_gpio_init(pio, PIN_DATA + i);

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

typedef struct {
  const char *name;
  uint8_t addr;
} reg_t;

static const reg_t regs[] = {
  { "R0", 0x0 }, { "R1", 0x2 }, { "R2", 0x4 }, { "R3", 0x6 }, { "R4", 0x8 },
  { "R5", 0xA }, { "R6", 0xC }, { "R7", 0xE }, { "T0", 0x1 }, { "T1", 0x3 },
  { "T2", 0x5 }, { "T3", 0x7 }, { "T4", 0x9 }, { "T5", 0xB }
};

//------------------------------------------------------------------------------

static inline void serial_init(void) {
  gpio_init_output(PIN_CS, 1);
  gpio_init_output(PIN_SDA, 0);
  gpio_init_output(PIN_SCL, 0);
}

static inline uint16_t serial_read(uint8_t addr) {
  uint16_t w = ((addr & 0xF) << 12) | (1u << 11);
  uint16_t data = 0;

  gpio_put(PIN_CS, 0);
  sleep_us(1);

  // A3..A0 + R/W
  for (int i = 15; i >= 11; i--) {
    gpio_put(PIN_SDA, (w >> i) & 1);
    sleep_us(1);

    gpio_put(PIN_SCL, 1);
    sleep_us(1);
    if (i == 11)
      gpio_set_dir(PIN_SDA, GPIO_IN);

    gpio_put(PIN_SCL, 0);
  }

  // D10..D0
  for (int i = 10; i >= 0; i--) {
    sleep_us(1);
    gpio_put(PIN_SCL, 1);
    sleep_us(1);
    data |= (uint16_t)gpio_get(PIN_SDA) << i;
    gpio_put(PIN_SCL, 0);
  }

  gpio_set_dir(PIN_SDA, GPIO_OUT);
  gpio_put(PIN_SDA, 0);
  sleep_us(1);
  gpio_put(PIN_CS, 1);
  sleep_us(2);

  return data;
}

static inline void serial_write(uint16_t data, bool wait_frame) {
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

  if (wait_frame)
    sleep_ms(20);
  else
    sleep_us(2);  // tW2 (CS high) >= 1 us
}

//------------------------------------------------------------------------------

static void dump_registers(void) {
  for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
    uint16_t v = serial_read(regs[i].addr) & 0x7FF;  // D10..D0

    printf("%s (0x%X): 0x%03X  ", regs[i].name, regs[i].addr, v);
    for (int b = 10; b >= 0; b--)
      putchar(((v >> b) & 1) ? '1' : '0');
    putchar('\n');

    sleep_ms(20);
  }
}

// Word = A3..A0 (address) | R/W=0 | D10..D0.
// Commands are latched at the next VSYNC, so writes to the same register
// (R0) must be at least one frame apart. DCLK/HSYNC/VSYNC must already run.
static inline void serial_reset(void) {
  serial_write(0x000D, true);   // R0: global reset initial
  serial_write(0x0005, true);   // R0: global reset (GRB=0, all registers default)
  serial_write(0x000D, true);   // R0: global reset recovery
  serial_write(0x6000, false);  // R3: SEL=000 -> UPS051 9.7 MHz
  serial_write(0x5062, false);  // T2: VDCEN=1 (internal VCOM DC), VCOMDC=0x22 -> 1.232 V
  serial_write(0x000D, false);  // R0: charge pump + DC-DC on; PWM off
  dump_registers();
}

//------------------------------------------------------------------------------
// Stream buffer

#define FRAME_LINES  262
#define V_START      13   // VSYNC line -> first active line (tvbp = 13 tH)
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
// backlight LED

#define PIN_LED_PWM  29

#define PWM_MIN_ON_US  0.4f
#define PWM_MIN_OFF_US 3.0f

//------------------------------------------------------------------------------

static uint pwm_slice, pwm_chan;
static uint32_t pwm_wrap;
static float pwm_period_us;

//------------------------------------------------------------------------------

static inline void led_pwm_init(uint32_t freq_hz) {
  if (freq_hz < 100)
    freq_hz = 100;
  else if (freq_hz > 25000)
    freq_hz = 25000;

  gpio_set_function(PIN_LED_PWM, GPIO_FUNC_PWM);
  pwm_slice = pwm_gpio_to_slice_num(PIN_LED_PWM);
  pwm_chan = pwm_gpio_to_channel(PIN_LED_PWM);

  float clk = (float)clock_get_hz(clk_sys);
  float div = 1.0f;
  if (clk / freq_hz > 65536.0f)
    div = clk / (freq_hz * 65536.0f) + 0.0625f;

  pwm_wrap = (uint32_t)(clk / (div * freq_hz)) - 1;
  pwm_period_us = 1e6f / freq_hz;

  pwm_config cfg = pwm_get_default_config();
  pwm_config_set_clkdiv(&cfg, div);
  pwm_config_set_wrap(&cfg, pwm_wrap);
  pwm_init(pwm_slice, &cfg, true);

  pwm_set_chan_level(pwm_slice, pwm_chan, 0);
}

void tft_led_pwm_set(uint8_t duty) {
  printf("pwm: duty=%d\n", duty);

  if (duty == 0) {
    pwm_set_chan_level(pwm_slice, pwm_chan, 0);
    return;
  }

  float on_us = pwm_period_us * duty / 100.0f;
  float off_us = pwm_period_us - on_us;

  if (off_us < PWM_MIN_OFF_US) {
    pwm_set_chan_level(pwm_slice, pwm_chan, pwm_wrap + 1);
    return;
  }

  if (on_us < PWM_MIN_ON_US)
    on_us = PWM_MIN_ON_US;

  uint32_t level = (uint32_t)((on_us / pwm_period_us) * (pwm_wrap + 1));
  pwm_set_chan_level(pwm_slice, pwm_chan, level);
}

//------------------------------------------------------------------------------
// TFT API

void tft_init(void) {
  led_pwm_init(1000);  // 1kHz

  stream_init();

  // The module has no RESET pin. Start the sync/clock stream first, then
  // configure the panel registers (they are latched at VSYNC).
  uint sm = pio_claim_unused_sm(pio0, true);
  uint offset = pio_add_program(pio0, &a025cn05_program);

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
  ROW(y)[x] = (rgb >> (16 - 8 * comp)) & 0xFF;
}
