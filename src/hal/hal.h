// Device-only hardware layer: display, input devices, developer console.
#pragma once
#include <stdint.h>

namespace hal {
void display_begin();     // ST7789 on the shared SPI bus + LVGL display; call after radio_init()
void backlight(uint8_t level);   // 0 = off, 1-16
void input_begin();       // keyboard, trackball, touch as LVGL input devices
void input_idle(bool idle); // screen off: poll the keyboard and touch panel less often
bool input_activity();    // true once after any input (wakes the screen)
void inject_key(uint32_t key);             // developer console
void inject_touch(int16_t x, int16_t y);   // one tap at x,y
void console_loop();      // reads commands from USB serial
const uint16_t* framebuffer();   // 320x240 RGB565 copy of what the panel shows
}
