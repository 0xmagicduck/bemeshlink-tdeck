#pragma once
#include <stdint.h>

namespace power {
uint16_t battery_mv();
uint8_t battery_percent();   // 0-100, smoothed (core/battery.h)
bool on_usb();               // voltage suggests the charger is attached
bool charging();             // on USB, or the reading shows a charger the board cannot see
int minutes_left();          // until empty, or until full while charging; -1 = not known yet
// Economy: dimmer screen (4/16 at most), screen off after 30 s at most, keyboard light off, no
// background Wi-Fi checks. Automatic under eco_threshold() % on battery, or forced by the user.
bool eco();                  // in effect now
bool eco_auto();
void set_eco_auto(bool on);
bool eco_forced();
void set_eco_forced(bool on);
uint8_t eco_threshold();     // percent
uint8_t brightness();        // 1-16, the saved level
uint8_t brightness_cap();    // what economy or the night screen allow now: 16 = no limit
void set_brightness(uint8_t level);
uint8_t keyboard_light();                 // 0-255, saved; lit only while the screen is on
void set_keyboard_light(uint8_t level);   // saves and applies
uint16_t screen_timeout_s(); // 0 = never
void set_screen_timeout_s(uint16_t s);
void screen_wake();          // call on any input; restores the backlight
bool screen_on();
void screen_off();           // now, without waiting for the timeout; any input wakes it
// Night screen: inside the night hours of Réglages > Sons, brightness 3/16 at most and a faint keyboard.
bool night_dim();
void set_night_dim(bool on);
void reboot();               // both flush() first
void shutdown();             // deep sleep until the trackball is pressed

// Pending writes to save before a reboot or power off: apps register once, from their boot().
// Hooks run on the main loop, must be quick, and must not register others.
inline void (*g_off_hooks[8])();
inline int g_off_n;
inline void at_off(void (*fn)()) { if (g_off_n < 8) g_off_hooks[g_off_n++] = fn; }
inline void flush() { for (int i = 0; i < g_off_n; i++) g_off_hooks[i](); }
void debug_fake_mv(uint16_t mv);   // console only: 0 = real reading
void tick();                 // main loop: screen timeout
}  // namespace power
