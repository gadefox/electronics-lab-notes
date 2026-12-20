#ifndef TFT_A015AN04_H
#define TFT_A015AN04_H

#include <stdint.h>

#define RGB666(r, g, b)  (((uint32_t)(r) << 12) | ((uint32_t)(g) << 6) | (uint32_t)(b))

#define TFT_W 282
#define TFT_H 220

void tft_init(void);
void tft_pixel(uint16_t x, uint16_t y, uint32_t rgb);

#endif // TFT_A015AN04_H
