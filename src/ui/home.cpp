// Home: a calm dashboard (clock, this node, the mesh pulse, what needs you) over a keypad of apps.
#include "internal.h"
#include "core/mesh_api.h"
#include "core/sys.h"
#include "core/power.h"
#include "core/battery.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace ui {

// ---- mesh pulse: frames heard per minute over the last half hour ----
static constexpr int PULSE_N = 30;
static uint16_t g_pulse[PULSE_N];
static uint32_t g_pulse_min;   // minute index of g_pulse[PULSE_N - 1]
static bool g_pulse_dirty;

static void pulse_advance() {
  uint32_t m = sys::millis() / 60000;
  if (m == g_pulse_min) return;
  uint32_t shift = m - g_pulse_min;
  if (shift >= (uint32_t)PULSE_N) memset(g_pulse, 0, sizeof g_pulse);
  else {
    memmove(g_pulse, g_pulse + shift, (PULSE_N - shift) * sizeof g_pulse[0]);
    memset(g_pulse + PULSE_N - shift, 0, shift * sizeof g_pulse[0]);
  }
  g_pulse_min = m;
  g_pulse_dirty = true;
}

void home_note_rx() {
  pulse_advance();
  if (g_pulse[PULSE_N - 1] < 0xFFFF) g_pulse[PULSE_N - 1]++;
  g_pulse_dirty = true;
}

#ifdef BML_SIM
// The simulator hears nothing: show a plausible evening on the Brussels mesh.
static void pulse_demo() {
  static bool done;
  if (done) return;
  done = true;
  static const uint8_t demo[PULSE_N] = {3, 5, 2, 0, 4, 7, 6, 3, 2, 5, 9, 12, 8, 4, 3,
                                        6, 4, 2, 1, 3, 5, 8, 11, 7, 5, 4, 6, 3, 5, 4};
  g_pulse_min = sys::millis() / 60000;
  for (int i = 0; i < PULSE_N; i++) g_pulse[i] = demo[i];
}
#endif

// ---- widgets ----
struct Key { App* app; lv_obj_t *badge, *live; };
static Key g_keys[16];
static int g_nkeys;
static lv_obj_t *g_batt_line;
static lv_obj_t *g_clock, *g_date, *g_name, *g_nodes, *g_pulse_obj, *g_pulse_cap, *g_alerts;
static int g_alerts_unread;

static void pulse_draw_cb(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  int h = a.y2 - a.y1 + 1, w = a.x2 - a.x1 + 1;
  int bw = (w + 1) / PULSE_N - 1;   // bar width, 1 px gaps
  int peak = 1;
  for (int v : g_pulse) if (v > peak) peak = v;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 1;
  for (int i = 0; i < PULSE_N; i++) {
    int v = g_pulse[i];
    int bh = v ? 2 + (h - 2) * v / peak : 1;
    int x = a.x1 + i * (bw + 1);
    d.bg_color = v ? color::accent : color::line;
    d.bg_opa = v && i < PULSE_N - 1 ? LV_OPA_80 : LV_OPA_COVER;   // the current minute stands out
    lv_area_t r = {x, a.y2 - bh + 1, x + bw - 1, a.y2};
    lv_draw_rect(layer, &d, &r);
  }
}

static void key_cb(lv_event_t* e) { open(((App*)lv_event_get_user_data(e))->id); }

static lv_obj_t* make_key(lv_obj_t* parent, App* a) {
  lv_obj_t* k = lv_obj_create(parent);
  lv_obj_remove_style_all(k);
  lv_obj_set_size(k, 74, 54);
  lv_obj_set_style_radius(k, 8, 0);
  lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(k, color::surface, 0);
  lv_obj_set_style_bg_color(k, color::accent, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(k, color::surface2, LV_STATE_PRESSED);
  lv_obj_set_style_text_color(k, color::text, 0);
  lv_obj_set_style_text_color(k, color::on_accent, LV_STATE_FOCUSED);
  lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(k, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* ic = label(k, a->icon, font_body, a->accent ? lv_color_hex(a->accent) : color::text_dim);
  paint_label(ic);
  lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 8, 8);
  lv_obj_t* nm = lv_label_create(k);   // inherits the key's text colour
  lv_label_set_text(nm, a->name);
  lv_obj_set_style_text_font(nm, font_small, 0);
  lv_obj_set_width(nm, 74 - 14);
  one_line(nm);
  lv_obj_align(nm, LV_ALIGN_BOTTOM_LEFT, 8, -7);
  Key& key = g_keys[g_nkeys++];
  key.app = a;
  key.badge = count_badge(k, badge(a->id));
  lv_obj_align(key.badge, LV_ALIGN_TOP_RIGHT, -6, 7);
  // A running activity (wardrive, tracking...) lights a small dot, like a recording lamp.
  key.live = lv_obj_create(k);
  lv_obj_remove_style_all(key.live);
  lv_obj_set_size(key.live, 6, 6);
  lv_obj_set_style_radius(key.live, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(key.live, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(key.live, color::accent, 0);
  lv_obj_set_style_bg_color(key.live, color::on_accent, ON_FOCUS);
  lv_obj_align(key.live, LV_ALIGN_TOP_RIGHT, -9, 12);
  lv_obj_add_flag(key.live, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(k, key_cb, LV_EVENT_CLICKED, a);
  focus_surface(k);
  return k;
}

static const char* const k_days[] = {"Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi"};
static const char* const k_months[] = {"janvier", "février", "mars", "avril", "mai", "juin", "juillet",
                                       "août", "septembre", "octobre", "novembre", "décembre"};

static void refresh_clock() {
  char buf[48];
  uint32_t now = mesh_api::now();
  if (now > 1700000000) {
    time_t t = now;
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
    if (strcmp(lv_label_get_text(g_clock), buf)) lv_label_set_text(g_clock, buf);
    snprintf(buf, sizeof buf, "%s %d %s", k_days[tm.tm_wday], tm.tm_mday, k_months[tm.tm_mon]);
  } else {
    if (strcmp(lv_label_get_text(g_clock), "--:--")) lv_label_set_text(g_clock, "--:--");
    snprintf(buf, sizeof buf, "Heure inconnue");
  }
  if (strcmp(lv_label_get_text(g_date), buf)) lv_label_set_text(g_date, buf);

  // autonomy under the date, once the gauge can tell
  char t[24];
  int left = power::minutes_left();
  battery::fmt_minutes(t, sizeof t, left);
  if (power::charging() && left == 0) snprintf(buf, sizeof buf, "Batterie pleine");
  else if (!t[0]) buf[0] = 0;
  else if (power::charging()) snprintf(buf, sizeof buf, "En charge, pleine dans %s", t);
  else snprintf(buf, sizeof buf, "Batterie : %s%s", t, power::eco() ? " · économie" : "");
  if (strcmp(lv_label_get_text(g_batt_line), buf)) lv_label_set_text(g_batt_line, buf);
}

static void refresh_mesh() {
  uint32_t now = mesh_api::now();
  int heard = 0, total = mesh_api::contact_count();
  mesh_api::Contact c;
  for (int i = 0; i < total; i++)
    if (mesh_api::contact_at(i, c) && c.last_heard && now - c.last_heard <= 3600) heard++;
  char buf[48];
  // "actif" = heard during the last hour
  if (heard) snprintf(buf, sizeof buf, "%d nœud%s actif%s", heard, heard > 1 ? "s" : "", heard > 1 ? "s" : "");
  else snprintf(buf, sizeof buf, total ? "Aucun nœud actif" : "Aucun nœud connu");
  if (strcmp(lv_label_get_text(g_nodes), buf)) lv_label_set_text(g_nodes, buf);
  mesh_api::SelfInfo me = mesh_api::self();   // unchanged text would still invalidate (an SPI flush)
  if (strcmp(lv_label_get_text(g_name), me.name)) lv_label_set_text(g_name, me.name);
}

static void refresh_pulse() {
  char buf[48];
  pulse_advance();
  if (g_pulse_dirty) {
    g_pulse_dirty = false;
    lv_obj_invalidate(g_pulse_obj);
    int sum = 0;
    for (int v : g_pulse) sum += v;
    if (sum) snprintf(buf, sizeof buf, "%d paquet%s en 30 min", sum, sum > 1 ? "s" : "");
    else snprintf(buf, sizeof buf, "Radio silencieuse");
    lv_label_set_text(g_pulse_cap, buf);
  }
}

// Badges and live dots on the keys, and the unread chip under the date. Rebuilt only on change.
static void refresh_alerts() {
  for (int i = 0; i < g_nkeys; i++) {
    Key& k = g_keys[i];
    int n = badge(k.app->id);
    count_badge_set(k.badge, n);
    bool live = *activity(k.app->id) && n == 0;   // the count wins the corner
    if (live == lv_obj_has_flag(k.live, LV_OBJ_FLAG_HIDDEN)) {
      if (live) lv_obj_remove_flag(k.live, LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(k.live, LV_OBJ_FLAG_HIDDEN);
    }
  }
  int unread = badge("messages");
  if (unread == g_alerts_unread) return;
  g_alerts_unread = unread;
  lv_obj_clean(g_alerts);
  if (unread) lv_obj_add_flag(g_batt_line, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_remove_flag(g_batt_line, LV_OBJ_FLAG_HIDDEN);
  if (unread) {
    char buf[48];
    snprintf(buf, sizeof buf, LV_SYMBOL_ENVELOPE "  %d message%s non lu%s", unread, unread > 1 ? "s" : "",
             unread > 1 ? "s" : "");
    chip(g_alerts, buf, Tone::Accent);
  }
}

void home_build(lv_obj_t* root) {
#ifdef BML_SIM
  pulse_demo();
#endif
  g_nkeys = 0;
  g_alerts_unread = -1;   // force the first build
  lv_obj_t* hero = lv_obj_create(root);
  lv_obj_remove_style_all(hero);
  lv_obj_set_size(hero, lv_pct(100), 98);
  lv_obj_remove_flag(hero, LV_OBJ_FLAG_SCROLLABLE);

  g_clock = label(hero, "", font_hero, color::text);
  lv_obj_set_pos(g_clock, PAD - 2, 3);   // cap top on the right column's cap line (measured in the sim)
  g_date = label(hero, "", font_small, color::text_dim);
  lv_obj_set_pos(g_date, PAD, 50);
  g_batt_line = label(hero, "", font_small, color::text_faint);   // the unread chip's slot, when it is not there
  lv_obj_set_pos(g_batt_line, PAD, 76);

  const int rx = 180, rw = W - rx - PAD;
  g_name = label(hero, "", font_body_strong, color::text);
  lv_obj_set_pos(g_name, rx, 2);
  lv_obj_set_width(g_name, rw);
  one_line(g_name);
  g_nodes = label(hero, "", font_small, color::text_dim);
  lv_obj_set_pos(g_nodes, rx, 20);
  lv_obj_set_width(g_nodes, rw);
  one_line(g_nodes);
  g_pulse_obj = lv_obj_create(hero);
  lv_obj_remove_style_all(g_pulse_obj);
  lv_obj_set_pos(g_pulse_obj, rx, 42);
  lv_obj_set_size(g_pulse_obj, PULSE_N * 4 - 1, 20);
  lv_obj_add_event_cb(g_pulse_obj, pulse_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
  g_pulse_cap = label(hero, "", font_small, color::text_faint);
  lv_obj_set_pos(g_pulse_cap, rx, 64);
  g_pulse_dirty = true;

  g_alerts = lv_obj_create(hero);
  lv_obj_remove_style_all(g_alerts);
  lv_obj_set_size(g_alerts, rx - PAD - SP2, LV_SIZE_CONTENT);
  lv_obj_set_pos(g_alerts, PAD, 72);
  lv_obj_set_flex_flow(g_alerts, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(g_alerts, 6, 0);
  lv_obj_remove_flag(g_alerts, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* keys = lv_obj_create(root);
  lv_obj_remove_style_all(keys);
  lv_obj_set_width(keys, lv_pct(100));
  lv_obj_set_flex_grow(keys, 1);
  lv_obj_set_flex_flow(keys, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_hor(keys, 5, 0);
  lv_obj_set_style_pad_top(keys, SP1, 0);
  lv_obj_set_style_pad_bottom(keys, 5, 0);
  lv_obj_set_style_pad_gap(keys, 4, 0);
  lv_obj_set_scroll_dir(keys, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(keys, LV_SCROLLBAR_MODE_OFF);
  for (int i = 0; i < APP_COUNT && g_nkeys < 16; i++)
    if (!APPS[i]->hidden) make_key(keys, APPS[i]);

  refresh_clock();
  refresh_mesh();
  refresh_pulse();
  refresh_alerts();
}

void home_destroy() {
  g_clock = g_date = g_batt_line = g_name = g_nodes = g_pulse_obj = g_pulse_cap = g_alerts = nullptr;
  g_nkeys = 0;
}

void home_tick() {
  if (!g_clock) return;
  refresh_clock();
  refresh_pulse();
  refresh_alerts();
  static uint32_t last_mesh;
  if (sys::millis() - last_mesh > 5000) {   // contact scan: up to 350 copies, not every second
    last_mesh = sys::millis();
    refresh_mesh();
  }
}
}  // namespace ui
