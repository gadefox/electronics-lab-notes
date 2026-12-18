#include <stdio.h>
#include "pico/status_led.h"
#include "pico/stdlib.h"
#include "a027dn01.h"
#include "button.h"
#include "hp8600ui.h"

#define TEST_UI  0
#define TEST_LCD  1

//------------------------------------------------------------------------------
// UI panel commands

#if TEST_UI

static size_t step;

static inline void test_led(void) {
  if (step == 0) {
    // All LEDs on, no blinking
    uint16_t state = UI_ALL_LEDS(UI_LED_ON);
    ui_led_set(UI_LED_BLINK_NO, state);

  } else if (step < 9) {
    // Only one LED on (walking single LED)
    uint8_t bit = (step - 1) << 1;
    uint16_t state = UI_LED(UI_LED_ON, bit);
    ui_led_set(UI_LED_BLINK_NO, state);

  } else if (step < 17) {
    // All LEDs blink fast, except one that stays solid on
    uint16_t state = UI_ALL_LEDS(UI_LED_BLINK);
    uint8_t bit = (step - 9) << 1;
    state &= ~UI_LED(UI_LED_BLINK, bit);
    state |= UI_LED(UI_LED_ON, bit);
    ui_led_set(UI_LED_BLINK_FAST, state);

  } else {
    // All LEDs on, except one that is off
    uint16_t state = UI_ALL_LEDS(UI_LED_ON);
    uint8_t bit = (step - 17) << 1;
    state &= ~UI_LED(UI_LED_ON, bit);
    ui_led_set(UI_LED_BLINK_NO, state);
  }

  step = (step + 1) % 25;
}

static inline void test_blink(void) {
  ui_led_blink_t blink;

  switch (step) {
    case 0: blink = UI_LED_BLINK_FAST; break;
    case 1: blink = UI_LED_BLINK_SLOW; break;
    case 2: blink = UI_LED_BLINK_FLASH; break;
  }

  ui_led2_set(blink, UI_LED_BLINK);
  ui_led_set(blink, UI_ALL_LEDS(UI_LED_BLINK));

  step = (step + 1) % 3;
}

static inline void test_lcd_led_level(void) {
  ui_lcd_led_level_t level;

  switch (step) {
    case 0: level = UI_LCD_LED_LEVEL_1; break;
    case 1: level = UI_LCD_LED_LEVEL_2; break;
    case 2: level = UI_LCD_LED_LEVEL_3; break;
    case 3: level = UI_LCD_LED_LEVEL_4; break;
  }

  ui_lcd_led_level_set(level);
  step = (step + 1) % 4;
}

static void test_cap_reg(uint8_t reg) {
  ui_err_t err = ui_cap_dbg_set(12, reg, 0);
  printf("cap_dbg_set(0x%02x) err=%d\n", reg, err);
  sleep_ms(20);

  uint16_t w;
  for (int i = 0; i < 7; i++) {
//    err = ui_cap_reg_get(&w);
    err = ui_cap_reg_get2(&w);
    printf("reg[0x%02x]=0x%04x err=%d\n", reg + i, w, err);
  }
}

static void on_button(void) {
  printf("step=%d\n", step);
  status_led_set_state(!(step % 2));

  test_blink();
}

//------------------------------------------------------------------------------

// Return a printable name for a key id
const char *ui_key_name(ui_key_t key) {
  switch (key) {
    case UI_KEY_RIGHT:    return "▶";
    case UI_KEY_QUESTION: return "?";
    case UI_KEY_CANCEL:   return "×";
    case UI_KEY_WIFI:     return "wifi";
    case UI_KEY_HOME:     return "home";
    case UI_KEY_LEFT:     return "◀";
    case UI_KEY_BACK:     return "back";
    case UI_KEY_STAR:     return "*";
    case UI_KEY_HASH:     return "#";
    case UI_KEY_0:        return "0";
    case UI_KEY_1:        return "1";
    case UI_KEY_2:        return "2";
    case UI_KEY_3:        return "3";
    case UI_KEY_4:        return "4";
    case UI_KEY_5:        return "5";
    case UI_KEY_6:        return "6";
    case UI_KEY_7:        return "7";
    case UI_KEY_8:        return "8";
    case UI_KEY_9:        return "9";
  }
}

static void on_touch_key(ui_key_t key) {
  if (key < UI_KEY_MAX) {
    const char *name = ui_key_name(key);
    printf("ui: touch: key=%s\n", name);
  }
}

static void on_touch_lcd(uint8_t x, uint8_t y, uint8_t state) {
  if (!state)
    printf("ui: touch: lcd x=%d y=%d\n", x, y);
}

#endif  /* TEST_UI */

//------------------------------------------------------------------------------
// LCD display

#if TEST_LCD

static void rect(int x0, int y0, int w, int h, uint32_t c) {
  for (int y = y0; y < y0 + h; y++)
    for (int x = x0; x < x0 + w; x++)
      tft_pixel(x, y, c);
}

// Alignment test: frame + colored corners + rulers + center cross.
// - Missing frame side  -> image is shifted that way (panel crops it).
// - Ruler: ticks every 1 dot (short), 5 dots (medium), 10 dots (long). Count
//   the short ticks before the first long one to read the crop in dots.
// - Corners: TL=red, TR=green, BL=blue, BR=yellow (also catches mirroring).
// The panel shows one color component per dot (delta layout), so vertical
// lines are 3 dots wide (one full R,G,B triad) to stay white, not tinted.
#define FRAME  3
#define PX  3  // subpixels per pixel horizontally (R,G,B)

// Rect in pixel units, converted to subpixel units on X.
static inline void rectp(int x, int y, int w, int h, uint32_t c) {
  rect(x * PX, y, w * PX, h, c);
}

static void pat_align(void) {
  const uint32_t WHITE = RGB888(255, 255, 255);
  const int W = TFT_W / PX;  // 320 pixels
  const int H = TFT_H;       // 240 pixels

  rectp(0, 0, W, H, RGB888(0, 0, 34));

  // frame
  rectp(0, 0, W, FRAME, WHITE);
  rectp(0, H - FRAME, W, FRAME, WHITE);
  rectp(0, 0, FRAME, H, WHITE);
  rectp(W - FRAME, 0, FRAME, H, WHITE);

  // corner markers, 12x12 pixels
  rectp(0, 0, 12, 12, RGB888(255, 0, 0));
  rectp(W - 12, 0, 12, 12, RGB888(0, 255, 0));
  rectp(0, H - 12, 12, 12, RGB888(0, 0, 255));
  rectp(W - 12, H - 12, 12, 12, RGB888(255, 255, 0));

  // rulers from the top-left and bottom-right corner, inside the frame
  for (int i = 14; i < 100; i++) {
    int len = (i % 10 == 0) ? 10 : (i % 5 == 0) ? 6 : 3;
    rectp(i, FRAME, 1, len, WHITE);                            // top, from left
    rectp(FRAME, i, len, 1, WHITE);                            // left, from top
    rectp(W - 1 - i, H - FRAME - len, 1, len, WHITE);          // bottom, from right
    rectp(W - FRAME - len, H - 1 - i, len, 1, WHITE);          // right, from bottom
  }

  // center cross, 30x30 pixels
  rectp(W / 2 - 15, H / 2 - 1, 30, 2, WHITE);
  rectp(W / 2 - 1, H / 2 - 15, 3, 30, WHITE);
}

// Alternating dots white/black: check the delta color pattern stays clean.
static void pat_stripes(void) {
  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++)
      tft_pixel(x, y, (x & 1) ? RGB888(255, 255, 255) : 0);
}

static void pat_solid(uint32_t c) { rect(0, 0, TFT_W, TFT_H, c); }

static void pat_bars(void) {
  static const uint32_t bars[8] = {
    RGB888(255, 255, 255), RGB888(255, 255, 0), RGB888(0, 255, 255),
    RGB888(0, 255, 0), RGB888(255, 0, 255), RGB888(255, 0, 0),
    RGB888(0, 0, 255), RGB888(0,0,0)
  };

  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++)
      tft_pixel(x, y, bars[x * 8 / TFT_W]);
}

// 256-level ramps: R, G, B, gray (top to bottom).
static void pat_gradient(void) {
  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++) {
      int v = x * 255 / (TFT_W - 1);
      uint32_t c = y < TFT_H / 4 ? RGB888(v, 0, 0) : y < TFT_H / 2 ? RGB888(0, v, 0)
                 : y < 3 * TFT_H / 4 ? RGB888(0, 0, v) : RGB888(v, v, v);
      tft_pixel(x, y, c);
    }
}

static void pat_red(void)   { pat_solid(RGB888(255, 0, 0)); }
static void pat_green(void) { pat_solid(RGB888(0, 255, 0)); }
static void pat_blue(void)  { pat_solid(RGB888(0, 0, 255)); }
static void pat_white(void) { pat_solid(RGB888(255, 255, 255)); }

static void (*const pats[])(void) = {
  pat_align, pat_bars, pat_gradient, pat_stripes,
  pat_red, pat_green, pat_blue, pat_white,
};

#define N_PATS  (sizeof(pats) / sizeof(pats[0]))

#endif  /* TEST_LCD */

//------------------------------------------------------------------------------

int main(void) {
  stdio_init_all();

#if TEST_UI
  while (!stdio_usb_connected())
    sleep_ms(100);

  status_led_init();
  button_init(PICO_DEFAULT_BUTTON_PIN, on_button);

  ui_init(on_touch_key, on_touch_lcd);
#endif  /* TEST_UI */

#if TEST_LCD
  tft_init();

  int pat_idx = 0;
  absolute_time_t next_pat = get_absolute_time();
#endif  /* TEST_LCD */

  while (true) {
    // Background tasks (non-blocking)
#if TEST_UI
    button_task_update();
    ui_task_update();
#endif  /* TEST_UI */

#if TEST_LCD
    if (time_reached(next_pat)) {
      pats[pat_idx]();
      pat_idx = (pat_idx + 1) % N_PATS;
      next_pat = make_timeout_time_ms(3000);
    }
#endif  /* TEST_LCD */
  }
}
