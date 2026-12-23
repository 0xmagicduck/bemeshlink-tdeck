#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include "power.h"
#include "settings.h"
#include "battery.h"
#include "net.h"
#include "ota.h"
#include "mesh_api.h"
#include "sound.h"
#include "screen_levels.h"
#include <time.h>
#include "hal/hal.h"
#include "target.h"

namespace power {

static uint8_t g_brightness = 12;
static uint16_t g_timeout = 60;
static uint32_t g_last_input;
static bool g_screen_on = true;
static bool g_loaded;
static uint8_t g_kbd = 64;
static battery::Gauge g_gauge;
static bool g_eco_auto = true, g_eco_forced, g_eco;
static bool g_night_dim, g_night;
static constexpr uint8_t ECO_THRESHOLD = 20;
static constexpr uint16_t ECO_TIMEOUT_S = 30;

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
  g_eco_auto = settings::get_int("eco_auto", 1) != 0;
  g_eco_forced = settings::get_int("eco_force", 0) != 0;
  g_night_dim = settings::get_int("night_scr", 0) != 0;
  g_gauge.begin(settings::get_int("bat_drain", 0) / 100.0f);
  kbd_write(g_kbd);   // the keyboard lights itself at power-up: impose ours
  g_last_input = millis();
}

// What the screen and keyboard get, economy and night applied.
static uint8_t eff_brightness() { return screen_level(g_brightness, g_eco, g_night); }
static uint8_t eff_kbd() { return kbd_level(g_kbd, g_eco, g_night); }
static bool night_time() {
  uint32_t now = mesh_api::now();
  if (!g_night_dim || now < 1700000000u) return false;
  time_t t = now;
  struct tm tm;
  localtime_r(&t, &tm);
  return sound::in_window(sound::night_from(), sound::night_to(), tm.tm_hour * 60 + tm.tm_min);
}
static uint16_t eff_timeout() { return g_eco && (!g_timeout || g_timeout > ECO_TIMEOUT_S) ? ECO_TIMEOUT_S : g_timeout; }

static uint16_t g_fake_mv;   // console "power fake <mV>": pretend to run on a cell at that voltage
void debug_fake_mv(uint16_t mv) { g_fake_mv = mv; }

uint16_t battery_mv() {
  if (g_fake_mv) return g_fake_mv;
  static uint16_t cached;
  static uint32_t at;
  if (!cached || millis() - at > 5000) { cached = board.getBattMilliVolts(); at = millis(); }
  return cached;
}

static void gauge_tick() {   // every 5 s: one reading, the economy decision, the learned drain now and then
  static uint32_t at, saved_at;
  uint32_t now = millis();
  if (at && now - at < 5000) return;
  at = now;
  g_gauge.feed(battery_mv(), now / 1000, on_usb());
  bool eco = g_eco_forced || (g_eco_auto && !g_gauge.charging() && g_gauge.percent() <= ECO_THRESHOLD);
  bool night = night_time();
  if (eco != g_eco || night != g_night) {
    g_eco = eco;
    g_night = night;
    if (g_screen_on) { hal::backlight(eff_brightness()); kbd_write(eff_kbd()); }
  }
  if (now - saved_at > 30 * 60 * 1000UL && g_gauge.learned() > 0) {
    saved_at = now;
    int v = (int)(g_gauge.learned() * 100);
    if (v != settings::get_int("bat_drain", 0)) settings::set_int("bat_drain", v);
  }
}

uint8_t battery_percent() { load(); gauge_tick(); return g_gauge.percent(); }
bool charging() { load(); gauge_tick(); return g_gauge.charging(); }
int minutes_left() { load(); gauge_tick(); return g_gauge.minutes_left(); }
bool eco() { load(); return g_eco; }
bool eco_auto() { load(); return g_eco_auto; }
void set_eco_auto(bool on) { load(); g_eco_auto = on; settings::set_int("eco_auto", on); }
bool eco_forced() { load(); return g_eco_forced; }
void set_eco_forced(bool on) { load(); g_eco_forced = on; settings::set_int("eco_force", on); }
uint8_t eco_threshold() { return ECO_THRESHOLD; }

bool on_usb() { return !g_fake_mv && battery_mv() > 4250 || (bool)Serial; }   // shortcut: no charge-status pin on the T-Deck

uint8_t brightness() { load(); return g_brightness; }
uint8_t brightness_cap() { load(); gauge_tick(); return screen_cap(g_eco, g_night); }
void set_brightness(uint8_t level) {
  load();
  g_brightness = level < 1 ? 1 : level > 16 ? 16 : level;
  settings::set_int("bright", g_brightness);
  if (g_screen_on) hal::backlight(eff_brightness());
}

uint8_t keyboard_light() { load(); return g_kbd; }
void set_keyboard_light(uint8_t level) {
  load();
  g_kbd = level;
  settings::set_int("kbd_light", level);
  if (g_screen_on) kbd_write(eff_kbd());
}

uint16_t screen_timeout_s() { load(); return g_timeout; }
void set_screen_timeout_s(uint16_t s) { load(); g_timeout = s; settings::set_int("scr_timeout", s); }

// 240 MHz while someone looks at the screen or the network works, 80 MHz otherwise (the radio, BLE
// and idle Wi-Fi run fine there). A TLS handshake is all computation: at 80 MHz it lasts long enough
// for servers to hang up, so requests and updates get the full speed and finish sooner.
static void apply_cpu() {
  static uint32_t cur = 240;
  ota::Phase ph = ota::progress().phase;
  bool fast = g_screen_on || net::busy() || ph == ota::Phase::Downloading || ph == ota::Phase::Verifying;
  uint32_t want = fast ? 240 : 80;
  if (want != cur) { cur = want; setCpuFrequencyMhz(want); }
}

void screen_wake() {
  load();
  g_last_input = millis();
  if (!g_screen_on) {
    g_screen_on = true;
    apply_cpu();
    hal::backlight(eff_brightness());
    kbd_write(eff_kbd());
  }
}

bool screen_on() { return g_screen_on; }

void screen_off() {
  g_screen_on = false;
  hal::backlight(0);
  kbd_write(0);
  hal::input_activity();   // the key that asked for it must not wake the screen on the next loop pass
}

bool night_dim() { load(); return g_night_dim; }
void set_night_dim(bool on) {
  load();
  g_night_dim = on;
  settings::set_int("night_scr", on);
  g_night = night_time();
  if (g_screen_on) { hal::backlight(eff_brightness()); kbd_write(eff_kbd()); }
}

// Called from the main loop: the gauge, the screen off after the timeout, the CPU speed.
void tick() {
  load();
  gauge_tick();
  uint16_t t = eff_timeout();
  if (g_screen_on && t && millis() - g_last_input > t * 1000UL) {
    screen_off();
  }
  apply_cpu();
}

void reboot() {
  flush();
  ESP.restart();
}

void shutdown() {
  flush();
  hal::backlight(0);
  kbd_write(0);
  // Off must be off: the radio would otherwise keep receiving, and the peripherals stay powered.
  radio_driver.powerOff();
  Serial1.end();   // GPS
  pinMode(PIN_PERF_POWERON, OUTPUT);
  digitalWrite(PIN_PERF_POWERON, LOW);
  gpio_hold_en((gpio_num_t)PIN_PERF_POWERON);   // released by TDeckBoard::begin()
  gpio_deep_sleep_hold_en();
  // Shutting down by clicking the trackball: wait for the release, or the same press wakes us.
  pinMode(PIN_USER_BTN, INPUT_PULLUP);
  for (uint32_t t = millis(); digitalRead(PIN_USER_BTN) == LOW && millis() - t < 5000;) delay(20);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_USER_BTN, 0);
  esp_deep_sleep_start();
}
}  // namespace power
