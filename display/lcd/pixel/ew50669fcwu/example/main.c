#include "pico/stdlib.h"
#include "ew50669fcwu.h"

//------------------------------------------------------------------------------

static void rect(int x0, int y0, int w, int h, bool on) {
  for (int y = y0; y < y0 + h; y++)
    for (int x = x0; x < x0 + w; x++)
      tft_pixel(x, y, on);
}

// Alignment test: frame + center cross.
// A missing frame side means the image is shifted that way (panel crops it).
#define FRAME  3

static void pat_align(void) {
  tft_clear(false);

  rect(0, 0, TFT_W, FRAME, true);
  rect(0, TFT_H - FRAME, TFT_W, FRAME, true);
  rect(0, 0, FRAME, TFT_H, true);
  rect(TFT_W - FRAME, 0, FRAME, TFT_H, true);

  rect(TFT_W / 2 - 20, TFT_H / 2 - 1, 40, 2, true);
  rect(TFT_W / 2 - 1, TFT_H / 2 - 20, 2, 40, true);
}

// Checkerboard with the given cell size in dots.
static void pat_checker(int cell) {
  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++)
      tft_pixel(x, y, ((x / cell) + (y / cell)) & 1);
}

static void pat_checker8(void) { pat_checker(8); }
static void pat_checker1(void) { pat_checker(1); }

static void pat_black(void) { tft_clear(false); }
static void pat_white(void) { tft_clear(true); }

static void (*const pats[])(void) = {
  pat_align, pat_checker8, pat_checker1, pat_black, pat_white,
};

#define N_PATS  (sizeof(pats) / sizeof(pats[0]))

//------------------------------------------------------------------------------

int main(void) {
  stdio_init_all();

  while (!stdio_usb_connected())
    sleep_ms(100);

  tft_init();
  tft_on();

  int pat_idx = 0;
  absolute_time_t next_pat = get_absolute_time();

  while (true) {
    if (time_reached(next_pat)) {
      pats[pat_idx]();
      pat_idx = (pat_idx + 1) % N_PATS;
      next_pat = make_timeout_time_ms(3000);
    }
  }
}
