// Home: a calm dashboard (clock, this node, the mesh pulse, what needs you) over a keypad of apps.
#include "internal.h"
#include "home_layout.h"
#include "apps/network/netdata.h"   // the score the Réseau app already cached: no request from home
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/settings.h"
#include "core/sound.h"
#include "core/sys.h"
#include "core/power.h"
#include "core/battery.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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
struct Key { App* app; lv_obj_t *box, *badge, *live, *letter; };
static Key g_keys[16];
static int g_nkeys;
static lv_obj_t *g_batt_line;
static lv_obj_t *g_clock, *g_date, *g_name, *g_nodes, *g_pulse_obj, *g_pulse_cap, *g_alerts;
static int g_alerts_unread;
static char g_last_app[16];   // the key to focus when home comes back

void home_opened(const char* id) { snprintf(g_last_app, sizeof g_last_app, "%s", id); }

// ---- keyboard shortcuts ----
static const struct { const char* id; char key; } SHORTCUTS[] = {
  {"messages", 'm'}, {"nodes", 'n'}, {"wardrive", 'w'}, {"map", 'c'},
  {"network", 'r'},  {"merle", 'e'},    {"radio", 'l'}, {"update", 'u'},   {"settings", 's'},
};
static char shortcut_of(const char* id) {
  for (auto& s : SHORTCUTS) if (!strcmp(s.id, id)) return s.key;
  return 0;
}

// ---- quick actions (Space on home, or a tap on the clock) ----
static void brightness_text(char* out, size_t n) {
  unsigned level = power::brightness(), cap = power::brightness_cap();
  if (level <= cap) snprintf(out, n, "Luminosité : %u/16", level);
  else snprintf(out, n, "Luminosité : %u/16 · %s : %u", level, cap == 3 ? "nuit" : "économie", cap);
}

static void quick_cb(int i, void*) {
  switch (i) {
    case 0:
      mesh_api::send_advert(true);
      toast("Annonce envoyée", Toast::Ok);
      break;
    case 1: {
      if (sound::volume()) {
        settings::set_int("snd_prev", sound::volume());
        sound::set_volume(0);
        toast("Son coupé");
      } else {
        sound::set_volume((uint8_t)settings::get_int("snd_prev", 6));
        toast("Son rétabli");
      }
      break;
    }
    case 2: {   // 4, 8, 12, 16, 4...
      int b = power::brightness() / 4 * 4 + 4;
      power::set_brightness((uint8_t)(b > 16 ? 4 : b));
      char t[64];
      brightness_text(t, sizeof t);
      toast(t);
      break;
    }
    case 3:
      net::set_enabled(!net::enabled());
      toast(net::enabled() ? "Wi-Fi activé" : "Wi-Fi coupé");
      break;
    case 4: power::screen_off(); break;
  }
}

void home_quick_actions() {
  char bright[64];
  brightness_text(bright, sizeof bright);
  const MenuItem items[] = {
    {LV_SYMBOL_UPLOAD, "Envoyer une annonce", false},
    {sound::volume() ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX, sound::volume() ? "Couper le son" : "Rétablir le son", false},
    {LV_SYMBOL_EYE_OPEN, bright, false},
    {LV_SYMBOL_WIFI, net::enabled() ? "Couper le Wi-Fi" : "Activer le Wi-Fi", false},
    {LV_SYMBOL_POWER, "Éteindre l’écran", false},
  };
  menu(nullptr, items, 5, quick_cb, nullptr);
}

// ---- network score (hero option) ----
static lv_obj_t *g_pulse_box, *g_score_box, *g_score, *g_score_level, *g_score_delta, *g_score_cap;

// The Réseau app's cache file: magic, size, netdata::Overview. False when absent, from another
// firmware layout, or older than 12 hours.
static bool cached_score(netdata::Overview& o) {
  const uint32_t n = sizeof(netdata::Overview);
  uint8_t* buf = (uint8_t*)malloc(n + 8);
  if (!buf) return false;
  uint32_t len = 0, hdr[2] = {};
  bool ok = sys::file_read("/net_ov.bin", buf, n + 8, len) && len == n + 8;
  if (ok) {
    memcpy(hdr, buf, 8);
    ok = hdr[0] == 0x4E4C4D42 && hdr[1] == n;   // "BMLN", network.cpp
    if (ok) memcpy(&o, buf + 8, n);
  }
  free(buf);
  uint32_t now = mesh_api::now();
  return ok && o.fetched && !isnan(o.score) && !(o.fetched > 1700000000u && now > o.fetched + 12 * 3600);
}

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

static void key_press_cb(lv_event_t* e) {
  uint32_t k = lv_event_get_key(e);
  if (k == ' ') { home_quick_actions(); return; }
  if (k >= 'A' && k <= 'Z') k += 'a' - 'A';
  for (auto& s : SHORTCUTS) if (k == (uint32_t)s.key) { open(s.id); return; }
}

static lv_obj_t* make_key(lv_obj_t* parent, App* a) {
  lv_obj_t* k = lv_obj_create(parent);
  lv_obj_remove_style_all(k);
  lv_obj_set_size(k, 60, 54);   // five a row: nine apps fit without scrolling
  lv_obj_set_style_radius(k, 8, 0);
  lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(k, color::surface, 0);
  lv_obj_set_style_bg_color(k, color::accent, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(k, color::surface2, LV_STATE_PRESSED);
  lv_obj_set_style_text_color(k, color::text, 0);
  lv_obj_set_style_text_color(k, color::on_accent, LV_STATE_FOCUSED);
  lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(k, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* ic = label(k, a->icon, font_title, a->accent ? lv_color_hex(a->accent) : color::accent);
  paint_label(ic);
  lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 8);
  lv_obj_t* nm = lv_label_create(k);   // inherits the key's text colour
  lv_label_set_text(nm, a->name);
  lv_obj_set_style_text_font(nm, font_small, 0);
  lv_obj_set_width(nm, 60);
  lv_obj_set_style_text_align(nm, LV_TEXT_ALIGN_CENTER, 0);
  one_line(nm);
  lv_obj_align(nm, LV_ALIGN_BOTTOM_MID, 0, -6);
  Key& key = g_keys[g_nkeys++];
  key.app = a;
  key.box = k;
  char letter[2] = {(char)(shortcut_of(a->id) ? shortcut_of(a->id) - 'a' + 'A' : 0), 0};
  key.letter = label(k, letter, font_small, color::text_faint);
  paint_label(key.letter, 166);
  lv_obj_align(key.letter, LV_ALIGN_TOP_LEFT, 6, 3);
  key.badge = count_badge(k, badge(a->id));
  lv_obj_align(key.badge, LV_ALIGN_TOP_RIGHT, -1, 2);
  // A running activity (wardrive, tracking...) lights a small dot, like a recording lamp.
  key.live = lv_obj_create(k);
  lv_obj_remove_style_all(key.live);
  lv_obj_set_size(key.live, 6, 6);
  lv_obj_set_style_radius(key.live, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(key.live, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(key.live, color::accent, 0);
  lv_obj_set_style_bg_color(key.live, color::on_accent, ON_FOCUS);
  lv_obj_align(key.live, LV_ALIGN_TOP_RIGHT, -8, 8);
  lv_obj_add_flag(key.live, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(k, key_cb, LV_EVENT_CLICKED, a);
  lv_obj_add_event_cb(k, key_press_cb, LV_EVENT_KEY, nullptr);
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

// The right column shows the mesh pulse, or the cached network score when chosen and fresh.
static void refresh_score() {
  netdata::Overview* o = (netdata::Overview*)malloc(sizeof(netdata::Overview));
  if (!o) return;
  bool show = settings::get_int("home_hero", 0) == 1 && cached_score(*o);
  lv_obj_t* on = show ? g_score_box : g_pulse_box;
  lv_obj_add_flag(show ? g_pulse_box : g_score_box, LV_OBJ_FLAG_HIDDEN);
  lv_obj_remove_flag(on, LV_OBJ_FLAG_HIDDEN);
  if (show) {
    bool area = o->area[0] && !isnan(o->area_score);
    float v = area ? o->area_score : o->score, before = area ? o->area_24h : o->score_24h;
    lv_label_set_text_fmt(g_score, "%d", (int)lroundf(v));
    bool ok = o->level == netdata::LEVEL_OK, bad = o->level == netdata::LEVEL_BAD, warn = o->level == netdata::LEVEL_WARN;
    lv_label_set_text(g_score_level, ok ? "Bon" : bad ? "Critique" : warn ? "Dégradé" : "Score");
    lv_obj_set_style_text_color(g_score_level, ok ? color::ok : bad ? color::danger : warn ? color::warn : color::text_dim, 0);
    int d = isnan(before) ? 0 : (int)lroundf(v - before);
    if (isnan(before)) lv_label_set_text(g_score_delta, "");
    else if (!d) lv_label_set_text(g_score_delta, "stable");
    else lv_label_set_text_fmt(g_score_delta, "%s%d en 24 h", d > 0 ? "+" : "−", abs(d));
    char age[24] = "";
    uint32_t now = mesh_api::now();
    if (o->fetched > 1700000000u && now >= o->fetched) {
      uint32_t m = (now - o->fetched) / 60;
      if (m < 2) snprintf(age, sizeof age, " · à l’instant");
      else if (m < 60) snprintf(age, sizeof age, " · il y a %u min", (unsigned)m);
      else snprintf(age, sizeof age, " · il y a %u h", (unsigned)(m / 60));
    }
    char up[12];
    upper_utf8(area ? o->area : "Belgique", up, sizeof up);
    lv_label_set_text_fmt(g_score_cap, "%s%s", up, age);
  }
  free(o);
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
  lv_obj_add_event_cb(hero, [](lv_event_t*) { home_quick_actions(); }, LV_EVENT_CLICKED, nullptr);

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
  auto column_box = [&]() {
    lv_obj_t* box = lv_obj_create(hero);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, rx, 20);
    lv_obj_set_size(box, rw, 62);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    return box;
  };
  g_pulse_box = column_box();
  g_nodes = label(g_pulse_box, "", font_small, color::text_dim);
  lv_obj_set_width(g_nodes, rw);
  one_line(g_nodes);
  g_pulse_obj = lv_obj_create(g_pulse_box);
  lv_obj_remove_style_all(g_pulse_obj);
  lv_obj_remove_flag(g_pulse_obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(g_pulse_obj, 0, 22);
  lv_obj_set_size(g_pulse_obj, PULSE_N * 4 - 1, 20);
  lv_obj_add_event_cb(g_pulse_obj, pulse_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
  g_pulse_cap = label(g_pulse_box, "", font_small, color::text_faint);
  lv_obj_set_pos(g_pulse_cap, 0, 44);
  g_pulse_dirty = true;
  g_score_box = column_box();
  g_score = label(g_score_box, "", font_display, color::text);
  lv_obj_set_pos(g_score, 0, 6);
  g_score_level = label(g_score_box, "", font_body_strong, color::text);
  lv_obj_set_pos(g_score_level, 56, 6);   // clears a score of 100
  g_score_delta = label(g_score_box, "", font_small, color::text_dim);
  lv_obj_set_pos(g_score_delta, 56, 24);
  g_score_cap = label(g_score_box, "", font_small, color::text_faint);
  lv_obj_set_pos(g_score_cap, 0, 44);
  lv_obj_set_width(g_score_cap, rw);
  one_line(g_score_cap);

  g_alerts = lv_obj_create(hero);
  lv_obj_remove_style_all(g_alerts);
  lv_obj_set_size(g_alerts, rx - PAD - SP2, LV_SIZE_CONTENT);
  lv_obj_set_pos(g_alerts, PAD, 72);
  lv_obj_set_flex_flow(g_alerts, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(g_alerts, 6, 0);
  lv_obj_remove_flag(g_alerts, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(g_alerts, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* keys = lv_obj_create(root);
  lv_obj_remove_style_all(keys);
  lv_obj_set_width(keys, lv_pct(100));
  lv_obj_set_flex_grow(keys, 1);
  lv_obj_set_flex_flow(keys, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_hor(keys, 4, 0);
  lv_obj_set_style_pad_top(keys, SP1, 0);
  lv_obj_set_style_pad_bottom(keys, 5, 0);
  lv_obj_set_style_pad_gap(keys, 3, 0);
  lv_obj_set_scroll_dir(keys, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(keys, LV_SCROLLBAR_MODE_OFF);
  const char* ids[HOME_MAX];
  App* apps[HOME_MAX];
  int n = 0;
  for (int i = 0; i < APP_COUNT && n < HOME_MAX; i++)
    if (!APPS[i]->hidden) { apps[n] = APPS[i]; ids[n++] = APPS[i]->id; }
  char saved[160];
  settings::get_str("home_apps", saved, sizeof saved);
  HomeApp order[HOME_MAX];
  int count = home_parse(saved, ids, n, "settings", order);
  lv_obj_t* back_to = nullptr;
  for (int i = 0; i < count; i++) {
    if (order[i].hidden) continue;
    lv_obj_t* k = make_key(keys, apps[order[i].index]);
    if (!strcmp(apps[order[i].index]->id, g_last_app)) back_to = k;
  }
  if (back_to) {
    lv_group_focus_obj(back_to);
    lv_obj_scroll_to_view(back_to, LV_ANIM_OFF);
  }

  refresh_clock();
  refresh_mesh();
  refresh_pulse();
  refresh_score();
  refresh_alerts();
}

void home_destroy() {
  g_clock = g_date = g_batt_line = g_name = g_nodes = g_pulse_obj = g_pulse_cap = g_alerts = nullptr;
  g_pulse_box = g_score_box = nullptr;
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
  static uint32_t last_score;
  if (sys::millis() - last_score > 60000) {   // one flash read a minute
    last_score = sys::millis();
    refresh_score();
  }
}
}  // namespace ui
