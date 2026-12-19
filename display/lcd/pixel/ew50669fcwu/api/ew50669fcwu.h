#ifndef EW50669FCWU_H
#define EW50669FCWU_H

#include <stdbool.h>
#include <stdint.h>

#define TFT_W 320
#define TFT_H 240

// Frame buffer: 1 bpp, TFT_W/8 bytes per row, LSB first (pixel x = bit x & 7
// of byte x >> 3), 1 = pixel on (dark).

// Starts the stream (DMA + PIO). DISPOFF stays low.
void tft_init(void);

// DISPOFF high/low. Call tft_on() only while the stream is running.
void tft_on(void);
void tft_off(void);

void tft_pixel(uint16_t x, uint16_t y, bool on);
void tft_clear(bool on);

#endif // EW50669FCWU_H
