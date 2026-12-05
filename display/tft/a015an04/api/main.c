#include "pico/stdlib.h"
#include "a015an04.h"

static void rect(int x0, int y0, int w, int h, uint16_t c) {
  for (int y = y0; y < y0 + h; y++)
    for (int x = x0; x < x0 + w; x++)
      tft_pixel(x, y, c);
}

// Alignment test: frame + colored corners + rulers + center cross.
// - Missing frame side  -> image is shifted that way (panel crops it).
// - Ruler: ticks every 1 px (short), 5 px (medium), 10 px (long). Count the
//   short ticks before the first long one to read the crop in pixels.
// - Corners: TL=red, TR=green, BL=blue, BR=yellow (also catches mirroring).
// Frame is 2 px thick: 1 px lines look tinted because the panel shows one
// color component per dot (delta layout).
static void pat_align(void) {
  const uint16_t WHITE = RGB444(15,15,15);
  rect(0, 0, TFT_W, TFT_H, RGB444(0,0,2));

  rect(0, 0, TFT_W, 2, WHITE);
  rect(0, TFT_H-2, TFT_W, 2, WHITE);
  rect(0, 0, 2, TFT_H, WHITE);
  rect(TFT_W-2, 0, 2, TFT_H, WHITE);

  rect(0, 0, 12, 12, RGB444(15,0,0));
  rect(TFT_W-12, 0, 12, 12, RGB444(0,15,0));
  rect(0, TFT_H-12, 12, 12, RGB444(0,0,15));
  rect(TFT_W-12, TFT_H-12, 12, 12, RGB444(15,15,0));

  // rulers from the top-left and bottom-right corner, inside the frame
  for (int i = 14; i < 100; i++) {
    int len = (i % 10 == 0) ? 10 : (i % 5 == 0) ? 6 : 3;
    rect(i, 2, 1, len, WHITE);                       // top, from left
    rect(2, i, len, 1, WHITE);                       // left, from top
    rect(TFT_W-1-i, TFT_H-2-len, 1, len, WHITE);     // bottom, from right
    rect(TFT_W-2-len, TFT_H-1-i, len, 1, WHITE);     // right, from bottom
  }

  rect(TFT_W/2 - 15, TFT_H/2 - 1, 30, 2, WHITE);
  rect(TFT_W/2 - 1, TFT_H/2 - 15, 2, 30, WHITE);
}

// Vertical stripes 1/2/3 px wide: check the delta color pattern stays clean.
static void pat_stripes(void) {
  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++)
      tft_pixel(x, y, (x & 1) ? RGB444(15,15,15) : 0);
}

static void pat_solid(uint16_t c) { rect(0, 0, TFT_W, TFT_H, c); }

static void pat_bars(void) {
  static const uint16_t bars[8] = {
    RGB444(15,15,15), RGB444(15,15,0), RGB444(0,15,15), RGB444(0,15,0),
    RGB444(15,0,15),  RGB444(15,0,0),  RGB444(0,0,15),  RGB444(0,0,0) };
  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++)
      tft_pixel(x, y, bars[x * 8 / TFT_W]);
}

static void pat_gradient(void) {
  for (int y = 0; y < TFT_H; y++)
    for (int x = 0; x < TFT_W; x++) {
      int v = x * 16 / TFT_W;
      uint16_t c = y < TFT_H/4   ? RGB444(v,0,0) : y < TFT_H/2 ? RGB444(0,v,0)
                 : y < 3*TFT_H/4 ? RGB444(0,0,v) : RGB444(v,v,v);
      tft_pixel(x, y, c);
    }
}

static void pat_red(void)   { pat_solid(RGB444(15, 0,  0)); }
static void pat_green(void) { pat_solid(RGB444(0,  15, 0)); }
static void pat_blue(void)  { pat_solid(RGB444(0,  0,  15)); }
static void pat_white(void) { pat_solid(RGB444(15, 15, 15)); }

static void (*const pats[])(void) = {
  pat_align, pat_bars, pat_gradient, pat_stripes,
  pat_red, pat_green, pat_blue, pat_white,
};

#define N_PATS  (sizeof(pats) / sizeof(pats[0]))

int main(void) {
  stdio_init_all();
  tft_init();

  while (true) {
    for (int i = 0; i < N_PATS; i++) {
      pats[i]();
      sleep_ms(3000);
    }
  }
}
