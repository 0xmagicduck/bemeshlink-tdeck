// Screen stack, status bar, boot splash, screen-off veil and the main loop hooks.
#include "internal.h"
#include "palette.h"
#include "src/misc/lv_area_private.h"      // lv_area_intersect
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/gps.h"
#include "core/power.h"
#include "core/sound.h"
#include "core/sys.h"
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>

namespace ui {

static lv_group_t* g_group;
static App* g_stack[8];
static int g_depth = 0;          // 0 = home
static uint32_t g_last_bar = 0;

struct Badge { const char* id; int count; char activity[24]; };
static Badge g_badges[16];

static Badge* badge_slot(const char* id, bool create) {
  for (auto& b : g_badges) if (b.id && strcmp(b.id, id) == 0) return &b;
  if (!create) return nullptr;
  for (auto& b : g_badges) if (!b.id) { b.id = id; return &b; }
  return nullptr;
}

lv_group_t* group() { return g_group; }

// Every focused object scrolls into view, whoever created it (instantly: scroll animations are
// full redraws of the list on a 40 MHz SPI panel).
void scroll_focused_into_view(lv_group_t* g) {
  lv_obj_t* o = lv_group_get_focused(g);
  if (o) lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF);
}
void focus(lv_obj_t* o) {
  if (lv_obj_get_group(o) != g_group) lv_group_add_obj(g_group, o);
  lv_group_focus_obj(o);
}
App* current() { return g_depth ? g_stack[g_depth - 1] : nullptr; }

static App* find_app(const char* id) {
  for (int i = 0; i < APP_COUNT; i++) if (strcmp(APPS[i]->id, id) == 0) return APPS[i];
  return nullptr;
}

static lv_obj_t* new_screen(lv_obj_t** root_out) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(scr, color::bg, 0);
  lv_obj_set_style_text_color(scr, color::text, 0);
  lv_obj_set_style_text_font(scr, font_body, 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* root = lv_obj_create(scr);
  lv_obj_remove_style_all(root);
  lv_obj_set_pos(root, 0, STATUS_H);
  lv_obj_set_size(root, W, H - STATUS_H);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  *root_out = root;
  return scr;
}

// Screen changes are cuts, not slides: on a 40 MHz SPI panel every animated frame is a full
// 150 KB redraw that stalls the mesh loop, and a three-frame slide reads as a stutter.
static void show(App* app) {
  lv_group_remove_all_objs(g_group);
  theme::force_dark(app && strcmp(app->id, "map") == 0);   // map tiles are dark
  lv_obj_t* root;
  lv_obj_t* scr = new_screen(&root);
  bar_set_home(app == nullptr);
  if (app) app->create(root);
  else home_build(root);
  lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, true);
}

static void leave_current() {
  overlay_dismiss();   // an open dialog, menu or picker must not outlive the screen it points into
  App* cur = current();
  if (cur && cur->destroy) cur->destroy();
  if (!cur) home_destroy();
}

static char g_arg[96];
static bool g_came_back;
const char* open_arg() { return g_arg; }
bool came_back() { return g_came_back; }

void open(const char* id) { open(id, nullptr); }

void open(const char* id, const char* arg) {
  snprintf(g_arg, sizeof g_arg, "%s", arg ? arg : "");
  App* a = find_app(id);
  if (!a || g_depth >= (int)(sizeof g_stack / sizeof g_stack[0])) return;
  if (current() == a) return;
  if (!g_depth) home_opened(a->id);
  leave_current();
  g_came_back = false;
  g_stack[g_depth++] = a;
  show(a);
}

void back() {
  App* cur = current();
  if (!cur) return;
  if (cur->on_back && cur->on_back()) return;
  leave_current();
  g_depth--;
  g_arg[0] = 0;
  g_came_back = true;
  show(current());
}

void home() {
  if (!current()) return;
  leave_current();
  g_depth = 0;
  g_arg[0] = 0;
  show(nullptr);
}

// ---------------- status bar ----------------
static lv_obj_t* g_bar;
static lv_obj_t *g_time, *g_activity, *g_unread, *g_ble, *g_wifi, *g_gps, *g_batt, *g_batt_pct;
static bool g_on_home;

void bar_set_home(bool on_home) {
  g_on_home = on_home;
  if (g_time) {
    if (on_home) lv_obj_add_flag(g_time, LV_OBJ_FLAG_HIDDEN);   // the home screen shows a big clock
    else lv_obj_remove_flag(g_time, LV_OBJ_FLAG_HIDDEN);
  }
}

static lv_obj_t* bar_icon(const char* sym) {
  lv_obj_t* l = label(g_bar, sym, font_small, color::text);
  lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
  return l;
}

static void build_bar() {
  g_bar = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g_bar);
  lv_obj_set_size(g_bar, W, STATUS_H);
  lv_obj_set_style_bg_opa(g_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g_bar, color::bg, 0);
  lv_obj_set_style_pad_left(g_bar, PAD, 0);
  lv_obj_set_style_pad_right(g_bar, SP2, 0);
  lv_obj_set_flex_flow(g_bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g_bar, 7, 0);
  lv_obj_remove_flag(g_bar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(g_bar, LV_OBJ_FLAG_SCROLLABLE);
  g_time = label(g_bar, "", font_small_strong, color::text);
  g_activity = label(g_bar, "", font_small_strong, color::accent);
  lv_obj_set_flex_grow(g_activity, 1);
  one_line(g_activity);
  g_unread = bar_icon("");
  lv_obj_set_style_text_color(g_unread, color::accent, 0);
  lv_obj_set_style_text_font(g_unread, font_small_strong, 0);
  g_ble = bar_icon(LV_SYMBOL_BLUETOOTH);
  g_wifi = bar_icon(LV_SYMBOL_WIFI);
  g_gps = bar_icon(icon::CROSSHAIRS);
  lv_obj_t* batt = lv_obj_create(g_bar);
  lv_obj_remove_style_all(batt);
  lv_obj_set_size(batt, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(batt, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(batt, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(batt, 4, 0);
  g_batt_pct = label(batt, "", font_small, color::text_dim);
  g_batt = battery_glyph(batt);
}

static void show_if(lv_obj_t* o, bool on) {
  if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  }
}
static void set_text(lv_obj_t* l, const char* s) {   // avoids invalidating (and an SPI flush) when unchanged
  if (strcmp(lv_label_get_text(l), s) != 0) lv_label_set_text(l, s);
}
static void set_color(lv_obj_t* l, lv_color_t c) {
  if (!lv_color_eq(lv_obj_get_style_text_color(l, 0), c)) lv_obj_set_style_text_color(l, c, 0);
}

const char* activity(const char* id) {
  Badge* b = badge_slot(id, false);
  return b ? b->activity : "";
}

const char* bar_activities() {
  static char buf[64];
  buf[0] = 0;
  for (auto& b : g_badges) {
    if (b.id && b.activity[0]) {
      if (buf[0]) strncat(buf, "   ", sizeof buf - strlen(buf) - 1);
      strncat(buf, b.activity, sizeof buf - strlen(buf) - 1);
    }
  }
  return buf;
}

static void refresh_bar() {
  char buf[64];
  uint32_t now = mesh_api::now();
  if (now > 1700000000) {
    time_t t = now;
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
  } else {
    snprintf(buf, sizeof buf, "--:--");
  }
  set_text(g_time, buf);

  set_text(g_activity, bar_activities());

  int unread = badge("messages");
  snprintf(buf, sizeof buf, LV_SYMBOL_ENVELOPE " %d", unread);
  set_text(g_unread, buf);
  show_if(g_unread, unread > 0);
  show_if(g_ble, mesh_api::self().ble_connected);
  net::State ns = net::state();
  show_if(g_wifi, ns == net::State::Online || ns == net::State::Connecting);
  set_color(g_wifi, ns == net::State::Online ? color::text : color::text_faint);
  bool gps_on = gps::enabled();
  show_if(g_gps, gps_on);
  set_color(g_gps, gps_on && gps::fix().valid ? color::text : color::text_faint);

  uint8_t pct = power::battery_percent();
  bool usb = power::on_usb();
  snprintf(buf, sizeof buf, "%u%%", pct);
  set_text(g_batt_pct, buf);
  set_color(g_batt_pct, pct <= 10 && !usb ? color::danger : color::text_dim);
  battery_glyph_set(g_batt, pct, usb);
}

void set_badge(const char* id, int count) {
  Badge* b = badge_slot(id, true);
  if (b) b->count = count;
}
int badge(const char* id) {
  Badge* b = badge_slot(id, false);
  return b ? b->count : 0;
}
void set_activity(const char* id, const char* text) {
  Badge* b = badge_slot(id, true);
  if (!b) return;
  snprintf(b->activity, sizeof b->activity, "%s", text ? text : "");
}

void theme_changed() {
  if (!g_bar) return;
  lv_obj_delete(g_bar);
  build_bar();
  bar_set_home(current() == nullptr);
  refresh_bar();
  lv_obj_set_style_bg_color(lv_screen_active(), color::bg, 0);
  lv_obj_set_style_text_color(lv_screen_active(), color::text, 0);
}

// ---------------- boot animation and screen-off veil ----------------
// The brand's signature, in step with the jingle (core/sound.cpp). 0-450 ms: the Chirp mark draws
// itself, bottom left to top right, as the notes climb. 560 ms, on the chord: two rings leave the mark
// like a transmission, the name rises into place and a yellow rule opens under it. 2 s: fade to the
// screen that is ready behind. Only the mark's area is redrawn per frame.
static uint32_t g_splash_t0;
static lv_color_t g_splash_accent;   // the splash is black whatever the canvas: dark-canvas tones only
static constexpr int SPL_CY = 88, SPL_MARK = 76, SPL_END = 2000;

static void splash_draw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords((lv_obj_t*)lv_event_get_current_target(e), &a);
  int t = (int)lv_tick_elaps(g_splash_t0);
  int cx = (a.x1 + a.x2 + 1) / 2, cy = (a.y1 + a.y2 + 1) / 2;
  for (int k = 0; k < 2; k++) {   // rings: radius grows, opacity falls
    int rt = t - 560 - k * 180;
    if (rt < 0 || rt >= 760) continue;
    int r = SPL_MARK / 2 - 6 + rt * 52 / 760;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_opa = LV_OPA_TRANSP;
    d.border_color = g_splash_accent;
    d.border_width = 2;
    d.border_opa = (lv_opa_t)((760 - rt) * 170 / 760);
    lv_area_t ra = {cx - r, cy - r, cx + r, cy + r};
    lv_draw_rect(layer, &d, &ra);
  }
  // the mark's two strokes on its 64 grid (chirp_draw_cb), each drawn up to its progress
  float s = SPL_MARK / 64.0f;
  int x0 = cx - SPL_MARK / 2, y0 = cy - SPL_MARK / 2;
  lv_area_t clip = {x0 + (int32_t)(13 * s + 0.5f), y0 + (int32_t)(13 * s + 0.5f),
                    x0 + (int32_t)(51 * s + 0.5f) - 1, y0 + (int32_t)(51 * s + 0.5f) - 1};
  lv_area_t saved = layer->_clip_area;
  if (lv_area_intersect(&layer->_clip_area, &saved, &clip)) {
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = g_splash_accent;
    d.width = (int32_t)(8 * s + 0.5f);
    const float seg[2][4] = {{7, 42, 39, 10}, {29, 58, 61, 26}};
    for (int k = 0; k < 2; k++) {
      float p = (t - k * 170) / 280.0f;
      if (p <= 0) continue;
      if (p > 1) p = 1;
      p = 1 - (1 - p) * (1 - p);   // ease out
      d.p1.x = x0 + seg[k][0] * s; d.p1.y = y0 + seg[k][1] * s;
      d.p2.x = x0 + (seg[k][0] + (seg[k][2] - seg[k][0]) * p) * s;
      d.p2.y = y0 + (seg[k][1] + (seg[k][3] - seg[k][1]) * p) * s;
      lv_draw_line(layer, &d);
    }
  }
  layer->_clip_area = saved;
}

static void splash_anim(lv_obj_t* o, lv_anim_exec_xcb_t cb, int from, int to, int ms, int delay) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, cb);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  lv_anim_set_delay(&a, delay);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_early_apply(&a, true);
  lv_anim_start(&a);
}

static void splash() {
  lv_obj_t* s = lv_obj_create(lv_layer_sys());
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, W, H);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);

  g_splash_t0 = lv_tick_get();
  g_splash_accent = lv_color_hex(palette::ACCENTS[theme::accent()].dark);
  lv_obj_t* m = lv_obj_create(s);   // the animated area: the mark and its rings
  lv_obj_remove_style_all(m);
  lv_obj_set_size(m, 208, 2 * SPL_CY);
  lv_obj_align(m, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_add_event_cb(m, splash_draw, LV_EVENT_DRAW_MAIN, nullptr);
  splash_anim(m, [](void* o, int32_t) { lv_obj_invalidate((lv_obj_t*)o); }, 0, 1600, 1600, 0);   // one redraw per frame

  lv_obj_t* n = label(s, "BeMeshLink", font_display, lv_color_hex(palette::CANVASES[0].text));
  lv_obj_align(n, LV_ALIGN_TOP_MID, 0, SPL_CY + SPL_MARK / 2 + 14);
  splash_anim(n, [](void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)v, 0); }, 0, 255, 380, 560);
  splash_anim(n, [](void* o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t*)o, v, 0); }, 12, 0, 420, 560);

  lv_obj_t* rule = lv_obj_create(s);
  lv_obj_remove_style_all(rule);
  lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(rule, g_splash_accent, 0);
  lv_obj_set_style_radius(rule, 1, 0);
  lv_obj_set_size(rule, 0, 2);
  lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, SPL_CY + SPL_MARK / 2 + 14 + 38);
  splash_anim(rule, [](void* o, int32_t v) { lv_obj_set_width((lv_obj_t*)o, v); }, 0, 44, 360, 820);

  char v[48];
  snprintf(v, sizeof v, "Le réseau maillé belge · v%s", sys::version());
  lv_obj_t* ver = label(s, v, font_small, lv_color_hex(palette::CANVASES[0].text_faint));
  lv_obj_align(ver, LV_ALIGN_BOTTOM_MID, 0, -12);
  splash_anim(ver, [](void* o, int32_t x) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)x, 0); }, 0, 255, 400, 1000);

  lv_obj_fade_out(s, 260, SPL_END);
  lv_obj_delete_delayed(s, SPL_END + 300);
  sound::play_jingle();
}

// Screen off: an opaque black veil on the system layer, so redraws behind it cost nothing.
// On wake it fades out in 120 ms, the only full-screen animation the firmware allows.
static lv_obj_t* g_veil;
static bool g_was_on = true;

static void veil_tick() {
  bool on = power::screen_on();
  if (on == g_was_on) return;
  g_was_on = on;
  if (!on) {
    if (g_veil) lv_obj_delete(g_veil);
    g_veil = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(g_veil);
    lv_obj_set_size(g_veil, W, H);
    lv_obj_set_style_bg_opa(g_veil, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(g_veil, lv_color_black(), 0);
    lv_refr_now(nullptr);
  }
  // no pixel is rendered or sent to the panel while the backlight is off: what changes meanwhile
  // is repainted in one go on wake
  lv_display_enable_invalidation(lv_display_get_default(), on);
  if (!on) return;
  lv_obj_invalidate(lv_screen_active());
  lv_obj_invalidate(lv_layer_top());
  lv_obj_invalidate(lv_layer_sys());
  if (g_veil) {
    lv_obj_fade_out(g_veil, 120, 0);
    lv_obj_delete_delayed(g_veil, 140);
    g_veil = nullptr;
  }
}

// ---------------- input ----------------
void key_event(uint32_t key) {
  if (key == LV_KEY_ESC) {
    if (overlay_close_top()) return;
    back();
  }
}

// ---------------- lifecycle ----------------
static void rx_listener(const mesh_api::Event& ev, void*) {
  if (ev.type == mesh_api::EV_RX_RAW) home_note_rx();
}

void begin() {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);   // Belgium
  tzset();
  theme_init(lv_display_get_default());
  g_group = lv_group_create();
  lv_group_set_wrap(g_group, true);
  lv_group_set_focus_cb(g_group, scroll_focused_into_view);
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
    if (lv_indev_get_type(i) == LV_INDEV_TYPE_KEYPAD || lv_indev_get_type(i) == LV_INDEV_TYPE_ENCODER)
      lv_indev_set_group(i, g_group);
  build_bar();
  mesh_api::subscribe(rx_listener, nullptr);
  for (int i = 0; i < APP_COUNT; i++) if (APPS[i]->boot) APPS[i]->boot();
  show(nullptr);
  refresh_bar();
  splash();
}

// Low battery: one warning per threshold, and below 2 % a clean shutdown before the cell browns out
// (a reset in the middle of a flash write can lose messages). Runs with the screen off too.
static void battery_watch() {
  static uint8_t warned = 101;   // lowest threshold announced since the last charge
  static uint32_t empty_since;
  static bool shutting;
  if (shutting) return;
  uint8_t pct = power::battery_percent();
  if (power::charging() || power::battery_mv() < 2500) { warned = 101; empty_since = 0; return; }   // < 2.5 V: no cell
  static const uint8_t T[] = {20, 10, 5};
  for (uint8_t t : T) {
    if (pct > t || warned <= t) continue;
    warned = t;
    char m[80];
    if (t == 20) snprintf(m, sizeof m, power::eco_auto() ? "Batterie à 20 %% : mode économie activé" : "Batterie à 20 %%");
    else if (t == 10) snprintf(m, sizeof m, "Batterie faible : 10 %%. Pensez à recharger.");
    else snprintf(m, sizeof m, "Batterie presque vide (5 %%). Branchez le chargeur.");
    toast(m, t == 20 ? Toast::Info : Toast::Warn);
    break;
  }
  uint32_t now = sys::millis();
  if (pct > 2 || now < 120000) { empty_since = 0; return; }   // the gauge needs a couple of minutes to settle
  if (!empty_since) { empty_since = now; return; }
  if (now - empty_since < 30000) return;
  power::screen_wake();
  toast("Batterie vide : l’appareil s’éteint. Rallumez-le après l’avoir rechargé.", Toast::Error);
  lv_timer_t* t = lv_timer_create([](lv_timer_t*) { power::shutdown(); }, 4000, nullptr);
  lv_timer_set_repeat_count(t, 1);
  shutting = true;
}

void loop() {
  for (int i = 0; i < APP_COUNT; i++) if (APPS[i]->bg_loop) APPS[i]->bg_loop();
  veil_tick();
  uint32_t now = sys::millis();
  static uint32_t last_batt;
  if (now - last_batt > 1000) { last_batt = now; battery_watch(); }
  if (now - g_last_bar > 1000 && power::screen_on()) {
    g_last_bar = now;
    refresh_bar();
    if (!current()) home_tick();
  }
}
}  // namespace ui
