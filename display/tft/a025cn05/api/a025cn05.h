#ifndef TFT_A025CN05_H
#define TFT_A015CN05_H

#include <stdint.h>

#define RGB888(r, g, b)  (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

#define TFT_W 480
#define TFT_H 240

void tft_init(void);
void tft_pixel(uint16_t x, uint16_t y, uint32_t rgb);
void tft_led_pwm_set(uint8_t duty);

#endif // TFT_A025CN05_H
