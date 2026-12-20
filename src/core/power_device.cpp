#include <Arduino.h>
#include <Wire.h>
#include <esp_sleep.h>
#include "power.h"
#include "settings.h"
#include "hal/hal.h"
#include "target.h"

namespace power {

static uint8_t g_brightness = 12;
static uint16_t g_timeout = 60;
static uint32_t g_last_input;
static bool g_screen_on = true;
static bool g_loaded;
static uint8_t g_kbd = 64;

static void kbd_write(uint8_t level) {   // the keyboard MCU (I2C 0x55) takes 0x01 then a PWM level
  Wire.beginTransmission(0x55);
  Wire.write(0x01);
  Wire.write(level);
  Wire.endTransmission();
}

static void load() {
  if (g_loaded) return;
  g_loaded = true;
  g_brightness = settings::get_int("bright", 12);
  g_timeout = settings::get_int("scr_timeout", 60);
  g_kbd = settings::get_int("kbd_light", 64);
  kbd_write(g_kbd);   // the keyboard lights itself at power-up: impose ours
  g_last_input = millis();
}

uint16_t battery_mv() {
  static uint16_t cached;
  static uint32_t at;
  if (!cached || millis() - at > 5000) { cached = board.getBattMilliVolts(); at = millis(); }
  return cached;
}

uint8_t battery_percent() {
  // Resting Li-ion curve (mV -> %), linear between points.
  static const uint16_t mv[] = {3300, 3600, 3700, 3750, 3800, 3850, 3900, 4000, 4100, 4200};
  static const uint8_t pc[] = {0, 5, 15, 30, 45, 55, 65, 80, 92, 100};
  uint16_t v = battery_mv();
  if (v <= mv[0]) return 0;
  for (int i = 1; i < 10; i++)
    if (v < mv[i]) return pc[i - 1] + (pc[i] - pc[i - 1]) * (v - mv[i - 1]) / (mv[i] - mv[i - 1]);
  return 100;
}

bool on_usb() { return battery_mv() > 4250 || (bool)Serial; }   // shortcut: no charge-status pin on the T-Deck

uint8_t brightness() { load(); return g_brightness; }
void set_brightness(uint8_t level) {
  load();
  g_brightness = level < 1 ? 1 : level > 16 ? 16 : level;
  settings::set_int("bright", g_brightness);
  if (g_screen_on) hal::backlight(g_brightness);
}

uint8_t keyboard_light() { load(); return g_kbd; }
void set_keyboard_light(uint8_t level) {
  load();
  g_kbd = level;
  settings::set_int("kbd_light", level);
  if (g_screen_on) kbd_write(level);
}

uint16_t screen_timeout_s() { load(); return g_timeout; }
void set_screen_timeout_s(uint16_t s) { load(); g_timeout = s; settings::set_int("scr_timeout", s); }

void screen_wake() {
  load();
  g_last_input = millis();
  if (!g_screen_on) { g_screen_on = true; hal::backlight(g_brightness); kbd_write(g_kbd); }
}

bool screen_on() { return g_screen_on; }

// Called from the main loop: dims the screen after the timeout.
void tick() {
  load();
  if (g_screen_on && g_timeout && millis() - g_last_input > g_timeout * 1000UL) {
    g_screen_on = false;
    hal::backlight(0);
    kbd_write(0);
  }
}

void reboot() { ESP.restart(); }

void shutdown() {
  hal::backlight(0);
  kbd_write(0);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_USER_BTN, 0);
  esp_deep_sleep_start();
}
}  // namespace power
