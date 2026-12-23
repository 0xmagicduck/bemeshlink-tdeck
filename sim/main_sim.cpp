// Desktop simulator: renders the real UI code (src/ui, src/apps) offscreen and writes PNG screenshots.
// Usage: sim/build/bml-sim "open:messages;key:next;key:enter;type:Salut;shot:chat" (see sim/README.md)
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <string>
#include "ui/ui.h"
#include "ui/recovery.h"
#include "core/net.h"
#include "core/mesh_api.h"
#include "core/settings.h"

static uint32_t g_ms = 1000;
uint32_t sim_millis() { return g_ms; }

static uint16_t g_fb[320 * 240];
static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  int w = a->x2 - a->x1 + 1;
  for (int y = a->y1; y <= a->y2; y++) memcpy(&g_fb[y * 320 + a->x1], px + (y - a->y1) * w * 2, w * 2);
  lv_display_flush_ready(d);
}

static uint32_t q[64]; static int qh, qt;
static int16_t tap_x = -1, tap_y = -1; static int tap_frames;
static void keypad_read(lv_indev_t*, lv_indev_data_t* d) {
  static bool pressed; static uint32_t last;
  if (pressed) { pressed = false; d->key = last; d->state = LV_INDEV_STATE_RELEASED; return; }
  while (qt != qh) {
    uint32_t k = q[qt]; qt = (qt + 1) % 64;
    if (ui::accent_key(k)) continue;   // long-press accents take the keys while open
    if (k == LV_KEY_ESC) { ui::key_event(k); continue; }
    last = k; pressed = true; d->key = k; d->state = LV_INDEV_STATE_PRESSED; return;
  }
  d->key = last; d->state = LV_INDEV_STATE_RELEASED;
}
static void touch_read(lv_indev_t*, lv_indev_data_t* d) {
  d->point.x = tap_x; d->point.y = tap_y;
  d->state = tap_frames > 0 ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  if (tap_frames > 0) tap_frames--;
}

static void run_ms(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10) { g_ms += 10; net::loop(); mesh_api::loop(); ui::loop(); lv_timer_handler(); }
}

static void shot(const char* name) {
  char ppm[512], png[512], cmd[1200];
  snprintf(ppm, sizeof ppm, "%s/out/%s.ppm", SIM_DIR, name);
  snprintf(png, sizeof png, "%s/out/%s.png", SIM_DIR, name);
  FILE* f = fopen(ppm, "wb");
  fprintf(f, "P6\n320 240\n255\n");
  for (int i = 0; i < 320 * 240; i++) {
    uint16_t c = g_fb[i];
    uint8_t rgb[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  snprintf(cmd, sizeof cmd, "magick '%s' '%s' && rm '%s'", ppm, png, ppm);
  if (system(cmd) == 0) printf("%s\n", png);
}

static uint32_t key_code(const char* s) {
  if (!strcmp(s, "enter")) return LV_KEY_ENTER;
  if (!strcmp(s, "esc") || !strcmp(s, "back")) return LV_KEY_ESC;
  if (!strcmp(s, "next") || !strcmp(s, "down")) return LV_KEY_NEXT;
  if (!strcmp(s, "prev") || !strcmp(s, "up")) return LV_KEY_PREV;
  if (!strcmp(s, "left")) return LV_KEY_LEFT;
  if (!strcmp(s, "right")) return LV_KEY_RIGHT;
  if (!strcmp(s, "bs")) return LV_KEY_BACKSPACE;
  return (uint8_t)s[0];
}
static void push(uint32_t k) { q[qh] = k; qh = (qh + 1) % 64; run_ms(60); }

int main(int argc, char** argv) {
  lv_init();
  lv_tick_set_cb(sim_millis);
  lv_display_t* d = lv_display_create(320, 240);
  static uint8_t buf[320 * 240 * 2];
  lv_display_set_buffers(d, buf, nullptr, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush_cb);
  lv_indev_t* kp = lv_indev_create(); lv_indev_set_type(kp, LV_INDEV_TYPE_KEYPAD); lv_indev_set_read_cb(kp, keypad_read);
  lv_indev_t* tp = lv_indev_create(); lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(tp, touch_read);
  net::begin();
  if (const char* e = getenv("BML_SET")) {   // saved integers, e.g. "accent=2,canvas=3"
    std::string all = e;
    for (char* kv = strtok(&all[0], ","); kv; kv = strtok(nullptr, ","))
      if (char* eq = strchr(kv, '=')) { *eq = 0; settings::set_int(kv, atoi(eq + 1)); }
  }
  if (getenv("BML_SIM_RECOVERY")) {   // the storage-failure screen replaces the whole UI (main.cpp)
    lv_bar_set_value(ui::recovery_screen(), 40, LV_ANIM_OFF);
    lv_refr_now(nullptr);   // no ui::loop(): there is no UI behind this screen
    shot("recovery");
    return 0;
  }
  ui::begin();
  run_ms(getenv("BML_BOOT_MS") ? atoi(getenv("BML_BOOT_MS")) : 2400);  // past the boot animation (gone by 2300 ms)

  std::string script = argc > 1 ? argv[1] : "";
  if (script.empty()) {   // default: launcher + every app's first screen
    script = "shot:home";
    for (int i = 0; i < APP_COUNT; i++) script += std::string(";open:") + APPS[i]->id + ";shot:" + APPS[i]->id + ";home";
  }
  char* s = strdup(script.c_str());
  char* rest = nullptr;   // the UI uses strtok itself (recent emoji): keep our own cursor
  for (char* step = strtok_r(s, ";", &rest); step; step = strtok_r(nullptr, ";", &rest)) {
    char* arg = strchr(step, ':');
    if (arg) *arg++ = 0;
    if (!strcmp(step, "open")) { ui::open(arg); run_ms(400); }
    else if (!strcmp(step, "home")) { ui::home(); run_ms(400); }
    else if (!strcmp(step, "key")) push(key_code(arg));
    else if (!strcmp(step, "type")) for (char* c = arg; *c; c++) push((uint8_t)*c);
    else if (!strcmp(step, "hold")) { push((uint8_t)*arg); ui::accent_open((uint8_t)*arg); run_ms(100); }   // long press
    else if (!strcmp(step, "tap")) { tap_x = atoi(arg); tap_y = atoi(strchr(arg, ',') + 1); tap_frames = 3; run_ms(200); }
    else if (!strcmp(step, "wait")) run_ms(atoi(arg));
    else if (!strcmp(step, "shot")) { run_ms(50); shot(arg); }
    else fprintf(stderr, "unknown step %s\n", step);
  }
  return 0;
}
