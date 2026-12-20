// Keyboard (ESP32-C3 at I2C 0x55), trackball (5 GPIO), GT911 touch (I2C 0x5D) as LVGL input devices.
#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include "hal.h"
#include "ui/ui.h"
#include "core/settings.h"
#include "core/kbd_matrix.h"

namespace hal {

static constexpr uint8_t KB_ADDR = 0x55;
static constexpr uint8_t TOUCH_ADDR = 0x5D;
static constexpr int PIN_TB_UP = 3, PIN_TB_DOWN = 15, PIN_TB_LEFT = 1, PIN_TB_RIGHT = 2, PIN_TB_CLICK = 0;
static constexpr int PIN_TOUCH_INT = 16;

static volatile int16_t tb_up, tb_down, tb_left, tb_right;
static void IRAM_ATTR isr_up() { tb_up++; }
static void IRAM_ATTR isr_down() { tb_down++; }
static void IRAM_ATTR isr_left() { tb_left++; }
static void IRAM_ATTR isr_right() { tb_right++; }

// Pending keys for the keypad indev (keyboard, trackball, console).
static uint32_t q[32];
static uint8_t q_head, q_tail;
static bool g_activity;
static void push_key(uint32_t k) {
  uint8_t next = (q_head + 1) % 32;
  if (next != q_tail) { q[q_head] = k; q_head = next; }
  g_activity = true;
}

void inject_key(uint32_t key) { push_key(key); }


bool input_activity() { bool a = g_activity; g_activity = false; return a; }

static bool kb_present;
static kbd::Reader kb;
static uint32_t kb_mode_sent;
static uint32_t last_tb;
static_assert(kbd::ENTER == LV_KEY_ENTER && kbd::BACKSPACE == LV_KEY_BACKSPACE, "kbd codes are LVGL key codes");

static void kb_emit(uint32_t code, void*) { push_key(code); }

static void kb_raw_mode() {   // ignored by keyboards older than June 2025: they stay in key mode
  Wire.beginTransmission(KB_ADDR);
  Wire.write(0x03);
  Wire.endTransmission();
}

static bool focused_is_textarea() {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  return f && lv_obj_check_type(f, &lv_textarea_class);
}

static void poll_hw() {
  if (kb_present) {
    uint32_t now = millis();
    // the keyboard falls back to key mode when it restarts: ask again now and then
    if (kb.mode() != kbd::Reader::Mode::Key && now - kb_mode_sent > 5000) { kb_raw_mode(); kb_mode_sent = now; }
    uint8_t b[5] = {0};
    uint8_t n = Wire.requestFrom(KB_ADDR, (uint8_t)5);
    for (uint8_t i = 0; i < n && i < 5; i++) b[i] = Wire.read();
    while (Wire.available()) Wire.read();
    kb.feed(b, now, kb_emit, nullptr);
  }
  // The trackball emits several pulses per detent; one key per 40 ms keeps it controllable.
  uint32_t now = millis();
  if (now - last_tb > 40) {
    int up = tb_up, down = tb_down, left = tb_left, right = tb_right;
    tb_up = tb_down = tb_left = tb_right = 0;
    int v = down - up, h = right - left;
    if (abs(v) >= abs(h) && v != 0) push_key(v > 0 ? LV_KEY_NEXT : LV_KEY_PREV);
    else if (h != 0) {
      if (focused_is_textarea()) push_key(h > 0 ? LV_KEY_RIGHT : LV_KEY_LEFT);
      else if (h < 0) push_key(LV_KEY_ESC);
      else push_key(LV_KEY_RIGHT);
    }
    if (v || h) last_tb = now;
  }
  static bool click_was;
  bool click = digitalRead(PIN_TB_CLICK) == LOW;
  if (click && !click_was) push_key(LV_KEY_ENTER);
  click_was = click;
}

static void keypad_read(lv_indev_t*, lv_indev_data_t* data) {
  static uint32_t last_key;
  static bool pressed;
  if (pressed) {               // release the key reported on the previous read
    pressed = false;
    data->key = last_key;
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  poll_hw();
  while (q_tail != q_head) {
    uint32_t k = q[q_tail];
    q_tail = (q_tail + 1) % 32;
    if (k & kbd::LONG) { ui::accent_open(k & ~kbd::LONG); continue; }
    if (k == kbd::COPY) { ui::clipboard_copy_focused(); continue; }
    if (k == kbd::PASTE) { ui::clipboard_paste_focused(); continue; }
    if (ui::accent_key(k)) continue;   // long-press accents take the keys while open
    if (k == LV_KEY_ESC) { ui::key_event(k); continue; }   // back is global, not per widget
    last_key = k;
    pressed = true;
    data->key = k;
    data->state = LV_INDEV_STATE_PRESSED;
    data->continue_reading = true;
    return;
  }
  data->key = last_key;
  data->state = LV_INDEV_STATE_RELEASED;
}

// ---- touch ----
static bool touch_present;
static int16_t inj_x = -1, inj_y = -1;
static uint8_t inj_frames;

void inject_touch(int16_t x, int16_t y) { inj_x = x; inj_y = y; inj_frames = 3; g_activity = true; }

static bool gt911_read(uint16_t reg, uint8_t* buf, uint8_t n) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TOUCH_ADDR, n) != n) return false;
  for (int i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
static void gt911_clear() {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x81); Wire.write(0x4E); Wire.write(0);
  Wire.endTransmission();
}

static void touch_read(lv_indev_t*, lv_indev_data_t* data) {
  if (inj_frames) {
    inj_frames--;
    data->point.x = inj_x;
    data->point.y = inj_y;
    data->state = inj_frames ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    return;
  }
  data->state = LV_INDEV_STATE_RELEASED;
  if (!touch_present) return;
  uint8_t st;
  if (!gt911_read(0x814E, &st, 1) || !(st & 0x80)) return;
  uint8_t pts = st & 0x0F;
  if (pts) {
    uint8_t p[4];
    if (gt911_read(0x8150, p, 4)) {
      int16_t rx = p[0] | (p[1] << 8), ry = p[2] | (p[3] << 8);
      // Panel is portrait-native; map to landscape. settings "touch_map" picks one of 4 rotations.
      switch (settings::get_int("touch_map", 1)) {
        case 0: data->point.x = rx; data->point.y = ry; break;
        case 1: data->point.x = ry; data->point.y = 239 - rx; break;
        case 2: data->point.x = 319 - ry; data->point.y = rx; break;
        default: data->point.x = 319 - rx; data->point.y = 239 - ry; break;
      }
      data->state = LV_INDEV_STATE_PRESSED;
      g_activity = true;
      static uint32_t last_log;
      if (millis() - last_log > 300) { last_log = millis(); Serial.printf("touch raw %d,%d\n", rx, ry); }
    }
  }
  gt911_clear();
}

static lv_indev_t *g_kp, *g_tp;

// Screen off: the keyboard and the touch panel are still read (a key or a tap wakes the screen), but
// four to six times less often. Each read is an I2C exchange: at full rate they take 15 % of the CPU.
void input_idle(bool idle) {
  if (!g_kp) return;
  lv_timer_set_period(lv_indev_get_read_timer(g_kp), idle ? 40 : 10);   // a raw press must be seen twice (core/kbd_matrix.h)
  lv_timer_set_period(lv_indev_get_read_timer(g_tp), idle ? 100 : LV_DEF_REFR_PERIOD);
}

void input_begin() {
  for (int p : {PIN_TB_UP, PIN_TB_DOWN, PIN_TB_LEFT, PIN_TB_RIGHT, PIN_TB_CLICK}) pinMode(p, INPUT_PULLUP);
  attachInterrupt(PIN_TB_UP, isr_up, FALLING);
  attachInterrupt(PIN_TB_DOWN, isr_down, FALLING);
  attachInterrupt(PIN_TB_LEFT, isr_left, FALLING);
  attachInterrupt(PIN_TB_RIGHT, isr_right, FALLING);

  Wire.beginTransmission(KB_ADDR);
  kb_present = Wire.endTransmission() == 0;
  pinMode(PIN_TOUCH_INT, INPUT);
  Wire.beginTransmission(TOUCH_ADDR);
  touch_present = Wire.endTransmission() == 0;
  Serial.printf("input: keyboard %s, touch %s\n", kb_present ? "ok" : "absent", touch_present ? "ok" : "absent");

  lv_indev_t* kp = lv_indev_create();
  lv_indev_set_type(kp, LV_INDEV_TYPE_KEYPAD);
  lv_indev_set_read_cb(kp, keypad_read);
  lv_timer_set_period(lv_indev_get_read_timer(kp), 10);   // a raw press must be seen twice (core/kbd_matrix.h)
  lv_indev_t* tp = lv_indev_create();
  lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(tp, touch_read);
  g_kp = kp;
  g_tp = tp;
}
}  // namespace hal
