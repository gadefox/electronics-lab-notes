#ifndef TFT_A027DN01_H
#define TFT_A027DN01_H

#include <stdint.h>

#define RGB888(r, g, b)  (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

#define TFT_W 960
#define TFT_H 240

void tft_init(void);
void tft_pixel(uint16_t x, uint16_t y, uint32_t rgb);

#endif // TFT_A027DN01_H
