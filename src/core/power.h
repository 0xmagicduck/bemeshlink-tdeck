#pragma once
#include <stdint.h>

namespace power {
uint16_t battery_mv();
uint8_t battery_percent();   // 0-100, from a Li-ion discharge curve
bool on_usb();               // voltage suggests the charger is attached
uint8_t brightness();        // 1-16
void set_brightness(uint8_t level);
void set_keyboard_light(uint8_t level);   // 0-255
uint16_t screen_timeout_s(); // 0 = never
void set_screen_timeout_s(uint16_t s);
void screen_wake();          // call on any input; restores the backlight
bool screen_on();
void reboot();
void shutdown();             // deep sleep until the trackball is pressed
void tick();                 // main loop: screen timeout
}  // namespace power
