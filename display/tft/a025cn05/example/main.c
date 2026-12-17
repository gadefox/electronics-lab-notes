#include "pico/status_led.h"
#include "pico/stdlib.h"
#include "a025cn05.h"
#include "button.h"

#define IMAGE     0
#define PATTERNS  1

#if IMAGE
#include "image.h"
#endif

//------------------------------------------------------------------------------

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

static void pat_align(void) {
  const uint32_t WHITE = RGB888(255, 255, 255);
  rect(0, 0, TFT_W, TFT_H, RGB888(0, 0, 34));

  rect(0, 0, TFT_W, FRAME, WHITE);
  rect(0, TFT_H - FRAME, TFT_W, FRAME, WHITE);
  rect(0, 0, FRAME, TFT_H, WHITE);
  rect(TFT_W - FRAME, 0, FRAME, TFT_H, WHITE);

  rect(0, 0, 12, 12, RGB888(255, 0, 0));
  rect(TFT_W - 12, 0, 12, 12, RGB888(0, 255, 0));
  rect(0, TFT_H - 12, 12, 12, RGB888(0, 0, 255));
  rect(TFT_W - 12, TFT_H - 12, 12, 12, RGB888(255, 255, 0));

  // rulers from the top-left and bottom-right corner, inside the frame
  for (int i = 14; i < 100; i++) {
    int len = (i % 10 == 0) ? 10 : (i % 5 == 0) ? 6 : 3;
    rect(i, FRAME, 1, len, WHITE);                            // top, from left
    rect(FRAME, i, len, 1, WHITE);                            // left, from top
    rect(TFT_W - 1 - i, TFT_H - FRAME - len, 1, len, WHITE);  // bottom, from right
    rect(TFT_W - FRAME - len, TFT_H - 1 - i, len, 1, WHITE);  // right, from bottom
  }

  rect(TFT_W / 2 - 15, TFT_H / 2 - 1, 30, 2, WHITE);
  rect(TFT_W / 2 - 1, TFT_H / 2 - 15, 3, 30, WHITE);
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

//------------------------------------------------------------------------------

static uint8_t pwm_idx;
static const uint8_t pwm_levels[] = { 10, 20, 40, 60, 80, 100 };

#define N_LEVELS (sizeof(pwm_levels) / sizeof(pwm_levels[0]))

static void on_button(void) {
  pwm_idx = (pwm_idx + 1) % N_LEVELS;
  status_led_set_state(!(pwm_idx % 2));
  tft_led_pwm_set(pwm_levels[pwm_idx]);
}

//------------------------------------------------------------------------------

#if IMAGE
static_assert(TFT_W == IMG_WIDTH, "image width");
static_assert(TFT_H == IMG_HEIGHT, "image height");

static void image_init(void) {
  for (uint16_t y = 0; y < TFT_H; y++) {
    for (uint16_t x = 0; x < TFT_W; x++) {
      uint32_t rgb = image_data[y * TFT_W + x];
      tft_pixel(x, y, rgb);
    }
  }
}
#endif  /* IMAGE */

//------------------------------------------------------------------------------

int main(void) {
  stdio_init_all();

//  while (!stdio_usb_connected())
//    sleep_ms(100);

  status_led_init();
  button_init(PICO_DEFAULT_BUTTON_PIN);
  button_set_callback(on_button);

  tft_init();
  on_button();

#if PATTERNS
  int pat_idx = 0;
  absolute_time_t next_pat = get_absolute_time();
#else
  image_init();
#endif  /* PATTERNS */

  while (true) {
    // Background tasks (non-blocking)
    button_task_update();

#if PATTERNS
    if (time_reached(next_pat)) {
      pats[pat_idx]();
      pat_idx = (pat_idx + 1) % N_PATS;
      next_pat = make_timeout_time_ms(3000);
    }
#endif  /* PATTERNS */
  }
}
