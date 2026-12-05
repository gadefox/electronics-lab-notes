#ifndef TFT_A015AN04_H
#define TFT_A015AN04_H

#define TFT_W 280
#define TFT_H 220

#define RGB444(r,g,b)  ((uint16_t)((((r)&0xF) << 8) | (((g)&0xF) << 4) | ((b) & 0xF)))

void tft_init(void);
void tft_pixel(int x, int y, uint16_t rgb444);

#endif // TFT_A015AN04_H
