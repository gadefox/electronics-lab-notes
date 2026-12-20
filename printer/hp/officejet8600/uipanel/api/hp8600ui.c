#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hp8600ui.h"

//------------------------------------------------------------------------------

static inline void gpio_init_output(int pin, bool val) {
  gpio_init(pin);
  gpio_put(pin, val);
  gpio_set_dir(pin, GPIO_OUT);
}

static inline void gpio_init_input(int pin) {
  gpio_init(pin);
  gpio_set_dir(pin, GPIO_IN);
}

static void dump(const char *name, const uint8_t *buf, uint n) {
  printf("ui: %s:", name);
  for (uint i = 0; i < n; i++)
    printf(" %02X", buf[i]);
  putchar('\n');
}

//------------------------------------------------------------------------------
// SPI + RESET (3 wire, no CS)

#define SPI  spi0

                      // cn1: GND 3, VCC 6, LED_A 8
#define PIN_IRQ   17  // 9
#define PIN_SCK   18  // 7
#define PIN_MISO  16  // 12
#define PIN_MOSI  19  // 11
#define PIN_NRST  20  // 10

//------------------------------------------------------------------------------

static inline void ui_spi_init(void) {
  spi_init(SPI, 50000);  // 50kHz

  // Mode 3: clock idles high, data sampled on the second (rising) edge
  spi_set_format(SPI, 8, SPI_CPOL_1, SPI_CPHA_1, SPI_MSB_FIRST);

  gpio_set_function(PIN_SCK,  GPIO_FUNC_SPI);
  gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
  gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
}

//------------------------------------------------------------------------------
// IRQ

static volatile bool irq_pending;
static bool is_ready;

//------------------------------------------------------------------------------

// Raw handler: does not take over the single gpio callback, so it can live
// next to other GPIO IRQ users (e.g. the button). Only sets a flag; SPI is
// done from the main loop in ui_task_update().
static void irq_handler(void) {
  if (gpio_get_irq_event_mask(PIN_IRQ) & GPIO_IRQ_EDGE_FALL) {
    gpio_acknowledge_irq(PIN_IRQ, GPIO_IRQ_EDGE_FALL);
    irq_pending = true;
//    printf("ui: irq\n");
  }
}

static inline void ui_irq_init(void) {
  gpio_init_input(PIN_IRQ);

  gpio_add_raw_irq_handler(PIN_IRQ, irq_handler);
  gpio_set_irq_enabled(PIN_IRQ, GPIO_IRQ_EDGE_FALL, true);
  irq_set_enabled(IO_IRQ_BANK0, true);
}

//------------------------------------------------------------------------------
// Transfer

// The slave is effectively LSB-first, the Pico SPI is MSB-only,
// so reverse every byte in software.
static inline uint8_t rev8(uint8_t b) {
  b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
  b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
  b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
  return b;
}

// Transfer one logical byte. Returns the slave's reply to the PREVIOUS byte.
static uint8_t xfer(uint8_t b) {
  uint8_t raw_tx = rev8(b);

  uint8_t raw_rx;
  spi_write_read_blocking(SPI, &raw_tx, &raw_rx, 1);
  busy_wait_us(100);                // min 100 us

  uint8_t ret = rev8(raw_rx);
//  printf(" tx=%x, rx=%x\n", b, ret);
  return ret;
}

// chk = CMD ^ LEN ^ DATA[0] ^ .. ^ DATA[LEN-1]
static uint8_t calc_checksum(uint8_t cmd, uint8_t len, const uint8_t *data) {
  uint8_t chk = cmd ^ len;

  for (uint8_t i = 0; i < len; i++)
    chk ^= data[i];

  return chk;
}

// NOTE: 6 bytes: cmd + len + checksum + 0x01 + 0x7F + 0x7F
//       len <= 7 bytes, rlen <= 8 bytes
static ui_err_t send_cmd(uint8_t cmd, const uint8_t *data, uint8_t len,
                         uint8_t *resp, uint8_t rlen) {
//  printf("ui: send cmd=%d len=%d rlen=%d\n", cmd, len, rlen);
  xfer(cmd);                              // reply is junk, ignore

  if (xfer(len) != 0x7F)                  // ACK for cmd
    return UI_ERR_ECHO;

  for (uint8_t i = 0; i < len; i++) {
    if (xfer(data[i]) != 0x7F)            // ACK for len / previous data byte
      return UI_ERR_ECHO;
  }

  uint8_t chk = calc_checksum(cmd, len, data);
  if (xfer(chk) != 0x7F)                  // ACK for last len/data byte
    return UI_ERR_ECHO;

  if (xfer(0x01) != cmd)                  // echo of cmd (reply to checksum)
    return UI_ERR_MARKER;

  if (xfer(0x7F) != rlen)                 // reply to the 0x01 request
    return UI_ERR_RESP_SIZE;              // slave is still mid-frame, flush before the next cmd

  for (uint8_t i = 0; i < rlen; i++)
    resp[i] = xfer(0x7F);                 // data[i]

  uint8_t rchk = calc_checksum(cmd, rlen, resp);
  if (xfer(0x7F) != rchk)                 // response checksum
    return UI_ERR_RESP_CHK;

  if (xfer(0x7F))                        // final status, 0x18 = error
    return UI_ERR_MARKER;

  return UI_OK;
}

//------------------------------------------------------------------------------
// Commands

ui_err_t ui_led_set(ui_led_blink_t blink, uint16_t state) {
  uint8_t req[3] = { blink, state & 0xFF, state >> 8 };

  return send_cmd(16, req, sizeof(req), NULL, 0);
}

ui_err_t ui_led2_set(ui_led_blink_t blink, uint8_t state) {
  uint8_t req[3] = { blink, state, 0 };

  return send_cmd(21, req, sizeof(req), NULL, 0);
}

ui_err_t ui_led2_fade(bool enable) {
  return send_cmd(22, (uint8_t *)&enable, sizeof(enable), NULL, 0);
}

ui_err_t ui_lcd_led_level_set(ui_lcd_led_level_t level) {
  uint8_t req[2] = { 9, (uint8_t)level };  // 9 ~ magic constant

  return send_cmd(17, req, sizeof(req), NULL, 0);
}

ui_err_t ui_lcd_led_on(void) {
  return send_cmd(18, NULL, 0, NULL, 0);
}

ui_err_t ui_lcd_led_off(void) {
  return send_cmd(19, NULL, 0, NULL, 0);
}

ui_err_t ui_cap_idx_set(uint8_t idx) {
  return send_cmd(66, &idx, sizeof(idx), NULL, 0);
}

ui_err_t ui_cap_dbg_set(bool touch_led_toggle_en, uint8_t cap_read_base_reg,
                        uint8_t cap_read_idx) {
  uint8_t req[3] = { touch_led_toggle_en, cap_read_base_reg, cap_read_idx };
  uint8_t resp;

  ui_err_t err = send_cmd(85, req, sizeof(req), &resp, sizeof(resp));
  if (err != UI_OK)
    return err;
  if (resp != 0x01)
    return UI_ERR_RESP_ACK;
  return UI_OK;
}

ui_err_t ui_cap_reg_get(uint16_t *w) {
  uint8_t resp[8];

  ui_err_t err = send_cmd(64, NULL, 0, resp, sizeof(resp));
  if (err != UI_OK)
    return err;

  // Rebuild 16-bit value from three 4-bit bytes
  *w = ((uint16_t)resp[0] << 12) | ((uint16_t)resp[1] << 8) |
       ((uint16_t)resp[2] <<  4) | (uint16_t)resp[3];
  return UI_OK;
}

ui_err_t ui_cap_reg_get2(uint16_t *w) {
  uint8_t resp[3];

  ui_err_t err = send_cmd(66, NULL, 0, resp, sizeof(resp));
  if (err != UI_OK)
    return err;

  // Rebuild 16-bit value from three 7-bit bytes
  *w = ((uint16_t)resp[0] << 14) | ((uint16_t)resp[1] << 7) | (uint16_t)resp[2];
  return UI_OK;
}

//------------------------------------------------------------------------------
// Event handling

static touch_key_callback_t touch_key_cb;
static touch_lcd_callback_t touch_lcd_cb;

//------------------------------------------------------------------------------

static int cap_get_row(uint8_t value) {
  uint8_t rows = (~value) & 0x7F;           // set bit = pressed line
  if (!rows)
    return -1;
  return __builtin_ctz(rows);
}

static ui_key_t numpad_get_key(const uint8_t *data) {
  for (int col = 0; col < 3; col++) {
    uint8_t row = cap_get_row(data[col]);

    if (row < 3)                        // rows 1-3
      return col + UI_KEY_1 + row * 3;
    if (row != 3)                       // row 4
      continue;

    switch (col) {
      case 0:                            // col 1
        return UI_KEY_STAR;
      case 1:                            // col 2
        return UI_KEY_0;
      default:                           // col 3
        return UI_KEY_HASH;
    }
  }

  return UI_KEY_MAX;
}

static void on_touch_keys(void) {
  uint8_t resp[8];

  ui_err_t err = send_cmd(49, NULL, 0, resp, sizeof(resp));
  if (err != UI_OK) {
    printf("ui: touch keys err=%d\n", err);
    return;
  }

  ui_key_t key;
  uint8_t row = cap_get_row(resp[7]);

  switch (row) {
    case 1: key = UI_KEY_BACK;     break;
    case 2: key = UI_KEY_LEFT;     break;
    case 3: key = UI_KEY_HOME;     break;
    case 4: key = UI_KEY_QUESTION; break;
    case 5: key = UI_KEY_RIGHT;    break;
    case 6: key = UI_KEY_CANCEL;   break;
    default:
      if (!cap_get_row(resp[6]))
        key = UI_KEY_WIFI;
      else
        key = numpad_get_key(&resp[2]);
      break;
  }

  touch_key_cb(key);
}

static bool check_data(const uint8_t *data, size_t len, uint8_t b) {
  for (size_t i = 0; i < len; i++) {
    if (data[i] != b)
      return false;
  }
  return true;
}

static void dump_data(const uint8_t *data, size_t len) {
  printf("ui: 0x");

  for (size_t i = 0; i < len; i++)
    printf("%02x", data[i]);

  printf("\n");
}

static void on_boot(void) {
  uint8_t data[8];

  // Test 0x7F response
  if (send_cmd(48, NULL, 0, data, 8) != UI_OK || !check_data(data, 8, 0x7F))
    return;

  // Test 0x00 response
  if (send_cmd(52, NULL, 0, data, 5) != UI_OK ||  !check_data(data, 5, 0))
    return;

  // Dump info1
  if (send_cmd(1, NULL, 0, data, 6) != UI_OK)
    return;

  dump_data(data, 6);

  // Dump info2
  if (send_cmd(6, NULL, 0, data, 6) != UI_OK)
    return;

  dump_data(data, 6);
  is_ready = true;
}

static void on_touch_lcd(void) {
  uint8_t resp[5];

  ui_err_t err = send_cmd(51, NULL, 0, resp, sizeof(resp));
  if (err == UI_OK)
    touch_lcd_cb(resp[0], resp[2], resp[4]);
  else
    printf("ui: touch lcd err=%d\n", err);
}

static void on_event(uint8_t event) {
//  printf("ui: event=%d\n", event);

  if (event & (1 << 0))
    on_touch_keys();

  if (event & (1 << 3))
    on_boot();

  if (event & (1 << 5))
    on_touch_lcd();
}

//------------------------------------------------------------------------------

void ui_reset(void) {
  gpio_put(PIN_NRST, 0);
  sleep_ms(1);                  // tINFP(NRST) min 500 ns
  gpio_put(PIN_NRST, 1);
}

void ui_init(touch_key_callback_t touch_key, touch_lcd_callback_t touch_lcd) {
  touch_key_cb = touch_key;
  touch_lcd_cb = touch_lcd;

  // Keep the MCU in reset until SPI is configured.
  gpio_init_output(PIN_NRST, 0);

  ui_spi_init();
  ui_irq_init();

  ui_reset();
  sleep_ms(10);
}

bool ui_ready(void) {
  return is_ready;
}

// Call from the main loop.
void ui_task_update(void) {
  if (!irq_pending)
    return;

  // Cleared before reading, so an edge during processing sets it again.
  irq_pending = false;

  for (int i = 0; i < 4; i++) {
    uint8_t event;

    ui_err_t err = send_cmd(2, NULL, 0, &event, 1);
    if (err != UI_OK) {
      printf("ui: event err=%d\n", err);
      return;
    }

    on_event(event);

    // Line still active -> more events waiting (a short pulse could be missed).
    if (gpio_get(PIN_IRQ) != 0)
      break;
  }
}
