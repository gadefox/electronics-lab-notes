#ifndef HP8600UI_H
#define HP8600UI_H

#include <stdbool.h>
#include <stdint.h>

//------------------------------------------------------------------------------

// Transfer result
typedef enum {
  UI_OK = 0,
  UI_ERR_ECHO,       // cmd/reqlen not echoed back
  UI_ERR_MARKER,     // marker missing
  UI_ERR_RESP_CHK,   // response checksum mismatch
  UI_ERR_RESP_SIZE,  // response length differs from what the command expects
  UI_ERR_RESP_ACK    // ACK response invalid
} ui_err_t;

// LED blink modes (second LED parameter)
typedef enum {
  UI_LED_BLINK_NO    = 0,
  UI_LED_BLINK_FAST  = 1,
  UI_LED_BLINK_SLOW  = 128,
  UI_LED_BLINK_FLASH = 255
} ui_led_blink_t;

// Per-LED state encoded in the mask bits (enable, blink)
typedef enum {
  UI_LED_OFF   = 0,  // enable=0
  UI_LED_ON    = 1,  // enable=1, blink=0
  UI_LED_BLINK = 3   // enable=1, blink=1 -> see mode
} ui_led_state_t;

// LED position inside the 16-bit mask (mask1 = low byte, mask2 = high byte).
// Value = bit shift of the LED's 2 bits (enable, blink).
typedef enum {
  UI_LED_NUMPAD   = 0,
  UI_LED_RIGHT    = 2,
  UI_LED_QUESTION = 4,
  UI_LED_CANCEL   = 6,
  UI_LED_WIFI     = 8,
  UI_LED_HOME     = 10,
  UI_LED_LEFT     = 12,
  UI_LED_BACK     = 14
} ui_led_t;

// Mask bits for one LED: UI_LED(UI_LED3, UI_LED_BLINK) | UI_LED(...)
#define UI_LED(state, bit)  ((uint16_t)((state) << (bit)))

#define UI_ALL_LEDS(state) ( \
  UI_LED(state, 0) | UI_LED(state, 2) | UI_LED(state, 4) | UI_LED(state, 6) | \
  UI_LED(state, 8) | UI_LED(state, 10) | UI_LED(state, 12) | UI_LED(state, 14))

typedef enum {
  UI_LCD_LED_LEVEL_1 = 1,   // dimmest
  UI_LCD_LED_LEVEL_2,
  UI_LCD_LED_LEVEL_3,
  UI_LCD_LED_LEVEL_4        // brightest
} ui_lcd_led_level_t;

typedef enum {
  UI_KEY_0,
  UI_KEY_1,
  UI_KEY_2,
  UI_KEY_3,
  UI_KEY_4,
  UI_KEY_5,
  UI_KEY_6,
  UI_KEY_7,
  UI_KEY_8,
  UI_KEY_9,
  UI_KEY_HOME,
  UI_KEY_LEFT,
  UI_KEY_BACK,
  UI_KEY_QUESTION,
  UI_KEY_RIGHT,
  UI_KEY_CANCEL,
  UI_KEY_WIFI,
  UI_KEY_STAR,
  UI_KEY_HASH,
  UI_KEY_MAX
} ui_key_t;

//------------------------------------------------------------------------------

// Callback functions
typedef void (*touch_key_callback_t)(ui_key_t key);
typedef void (*touch_lcd_callback_t)(uint8_t x, uint8_t y, uint8_t state);

void ui_init(touch_key_callback_t touch_key, touch_lcd_callback_t touch_lcd);
void ui_reset(void);
void ui_task_update(void);  // call from the main loop
bool ui_ready(void);        // true after the panel reported "boot"

// Commands
ui_err_t ui_led_set(ui_led_blink_t blink, uint16_t state);
ui_err_t ui_led2_set(ui_led_blink_t blink, uint8_t state);
ui_err_t ui_led2_fade(bool enable);
ui_err_t ui_lcd_led_level_set(ui_lcd_led_level_t level);
ui_err_t ui_lcd_led_on(void);
ui_err_t ui_lcd_led_off(void);

ui_err_t ui_cap_idx_set(uint8_t idx);
ui_err_t ui_cap_dbg_set(bool touch_led_toggle_en, uint8_t cap_read_base_reg,
                         uint8_t cap_read_idx);
ui_err_t ui_cap_read_set(bool touch_led_toggle_en, uint8_t cap_read_base_reg,
                         uint8_t cap_read_idx);
ui_err_t ui_cap_reg_get(uint16_t *w);
ui_err_t ui_cap_reg_get2(uint16_t *w);

#endif // HP8600UI_H
