// Radio: field tools for people who run the mesh. A hub with the current radio settings and the
// tools: packet monitor, signal history and duty cycle, repeater link test, GPS, and the field survey
// of survey.cpp (scan, neighbours, 24 h channel, capture, report).
// Packets are captured from boot (boot() subscribes), so the monitor has history when opened.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <new>
#include <initializer_list>
#include "ui/ui.h"
#include "core/mesh_api.h"
#include "core/gps.h"
#include "radio_core.h"
#include "radio_mesh.h"
#include "radio_ui.h"
#include "apps/nodes/nodes_mesh.h"

using radio::Frame;
using namespace radioui;

// ============================ data (lives across screens) ============================

struct Entry {
  uint32_t seq, ms, epoch;
  float rssi, snr;
  uint16_t len;
  uint8_t raw[255];
};
static constexpr int LOG_N = 48;
static uint32_t g_seq;                     // frames stored in the log so far
static uint32_t g_heard;                   // frames heard since boot (paused or not)
static uint32_t g_type_n[radio::PT_COUNT], g_bad_n;
static uint32_t g_last_ms;
static uint8_t g_last_type = 0xFF;
static float g_last_rssi, g_last_snr;
static bool g_paused;
static uint32_t g_missed;                  // heard while paused
static int g_filter = -1;                  // payload type, -1 = all
// One ~15 KB block allocated at boot, so it lands in PSRAM and spares internal RAM.
struct Store {
  radio::History hist;
  Entry detail;               // copy of the frame on the detail page
  Entry log[LOG_N];           // ring, newest at (g_seq - 1) % LOG_N
};
static Store* g_st;
static bool g_log_dirty;

static void on_mesh(const mesh_api::Event& ev, void*) {
  survey::on_event(ev);
  if (!g_st || ev.type != mesh_api::EV_RX_RAW || !ev.raw || ev.raw_len < 2) return;
  uint32_t now = radio::clock_ms();
  mesh_api::RadioStats r = mesh_api::radio();
  g_st->hist.rx(now, ev.rssi, ev.snr, radio::meshcore_airtime_ms(ev.raw_len, r.sf, r.bw_khz, r.cr));
  g_st->hist.tx_total(now, radio::tx_airtime_total_ms());
  g_heard++;
  g_last_ms = now;
  g_last_rssi = ev.rssi;
  g_last_snr = ev.snr;
  Frame f;
  if (radio::decode(ev.raw, ev.raw_len, f)) { g_type_n[f.type]++; g_last_type = f.type; }
  else { g_bad_n++; g_last_type = 0xFF; }
  if (g_paused) { g_missed++; return; }
  Entry& e = g_st->log[g_seq % LOG_N];
  e.seq = g_seq++;
  e.ms = now;
  e.epoch = radio::epoch_now();
  e.rssi = ev.rssi;
  e.snr = ev.snr;
  e.len = ev.raw_len > 255 ? 255 : ev.raw_len;
  memcpy(e.raw, ev.raw, e.len);
  g_log_dirty = true;
}

// ---- repeater link test ----
// A repeater only decrypts requests from clients in its access list, which a login fills: the test logs
// in first (guest password, blank by default) and asks for the password when that fails.
static constexpr int LT_N = 20, LT_N_FLOOD = 5, LT_GIVE_UP = 3;
enum : uint8_t { LT_PENDING, LT_OK, LT_LOST };
static struct {
  uint8_t key[32];
  char name[32];
  int8_t path_len;
  bool active, running, waiting, login, locked;
  int sent, ok, total;
  uint8_t res[LT_N];
  uint32_t gen, sent_ms, next_ms, rtt_sum, rtt_last;
  float snr_there, snr_here;
  bool have_status;
  radio::RepeaterStatus st;
} g_lt;
static bool g_lt_dirty;

// The repeater does not answer us: stop transmitting and ask for a password.
static void lt_lock() {
  g_lt.running = g_lt.waiting = g_lt.login = false;
  g_lt.locked = true;
}

static void lt_reply(bool ok, const uint8_t* data, int len, void* ctx) {
  if ((uintptr_t)ctx != g_lt.gen || !g_lt.waiting) return;   // a stopped or older test
  uint32_t now = radio::clock_ms();
  g_lt.waiting = false;
  int i = g_lt.sent - 1;
  radio::RepeaterStatus st;
  if (ok && radio::decode_status(data, len, st)) {
    g_lt.res[i] = LT_OK;
    g_lt.ok++;
    g_lt.rtt_last = now - g_lt.sent_ms;
    g_lt.rtt_sum += g_lt.rtt_last;
    g_lt.st = st;
    g_lt.have_status = true;
    g_lt.snr_there = st.last_snr;
    g_lt.snr_here = mesh_api::radio().last_snr;   // the reply is the frame we just received
  } else {
    g_lt.res[i] = LT_LOST;
  }
  // the login worked, so silence is the link, not the password: stop transmitting, keep the result
  if (g_lt.sent >= g_lt.total || (!g_lt.ok && g_lt.sent >= LT_GIVE_UP)) g_lt.running = false;
  else g_lt.next_ms = now + 2500;
  g_lt_dirty = true;
}

static void lt_login_done(bool ok, bool, bool, void* ctx) {
  if ((uintptr_t)ctx != g_lt.gen || !g_lt.login) return;
  g_lt.login = false;
  if (ok) {
    mesh_api::Contact c;   // the reply to a flooded login brings the path back
    if (mesh_api::contact_find(g_lt.key, 32, c)) g_lt.path_len = c.path_len;
    g_lt.total = g_lt.path_len < 0 ? LT_N_FLOOD : LT_N;   // without a path every request floods the mesh
    g_lt.running = true;
    g_lt.next_ms = radio::clock_ms() + 1000;
  } else {
    lt_lock();
  }
  g_lt_dirty = true;
}

static void lt_start(const mesh_api::Contact& c, const char* password) {
  memset(&g_lt.res, 0, sizeof g_lt.res);
  memcpy(g_lt.key, c.pub_key, 32);
  snprintf(g_lt.name, sizeof g_lt.name, "%s", c.name);
  g_lt.path_len = c.path_len;
  g_lt.total = c.path_len < 0 ? LT_N_FLOOD : LT_N;
  g_lt.gen++;
  g_lt.active = g_lt.login = true;
  g_lt.running = g_lt.waiting = g_lt.have_status = g_lt.locked = false;
  g_lt.sent = g_lt.ok = 0;
  g_lt.rtt_sum = g_lt.rtt_last = 0;
  g_lt_dirty = true;
  if (!nodes_mesh::login(g_lt.key, password, lt_login_done, (void*)(uintptr_t)g_lt.gen)) {
    g_lt.login = false;
    ui::toast("Connexion impossible pour l'instant, réessayez.", ui::Toast::Warn);
  }
}

static void lt_stop() {
  g_lt.gen++;   // late replies are ignored
  if (g_lt.login) nodes_mesh::login_cancel();
  if (g_lt.waiting && g_lt.sent > 0) g_lt.sent--;
  g_lt.running = g_lt.waiting = g_lt.login = false;
  g_lt_dirty = true;
}

static void lt_tick() {
  if (!g_lt.running || g_lt.waiting || (int32_t)(radio::clock_ms() - g_lt.next_ms) < 0) return;
  g_lt.sent++;
  g_lt.waiting = true;
  g_lt.sent_ms = radio::clock_ms();
  g_lt_dirty = true;
  if (!radio::request_status(g_lt.key, lt_reply, (void*)(uintptr_t)g_lt.gen))
    lt_reply(false, nullptr, 0, (void*)(uintptr_t)g_lt.gen);   // not sent: count it as lost
}

namespace radioui {
bool link_result(LinkResult& o) {
  int done = g_lt.sent - (g_lt.waiting ? 1 : 0);
  if (!g_lt.active || done <= 0) return false;
  o = {g_lt.name, done, g_lt.ok};
  return true;
}
uint32_t frames_heard() { return g_heard; }
}  // namespace radioui

float radio::tx_duty_pct() { return g_st ? g_st->hist.tx_duty_pct(radio::clock_ms()) : 0; }

// ============================ formatting helpers ============================

namespace radioui {
char* dec(char* b, size_t n, double v, int d) { return radio::fmt_dec(b, n, v, d); }
}

static void fmt_clock(char* b, size_t n, uint32_t epoch) {
  time_t t = epoch;
  struct tm tm;
  localtime_r(&t, &tm);
  snprintf(b, n, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
}

// Wall-clock time of a frame, or its age when the clock was not set yet.
static void fmt_when(char* b, size_t n, const Entry& e) {
  if (e.epoch > 1700000000) fmt_clock(b, n, e.epoch);
  else snprintf(b, n, "-%us", (unsigned)((radio::clock_ms() - e.ms) / 1000));
}

void radioui::fmt_ago(char* b, size_t n, uint32_t s) {
  if (s < 2) snprintf(b, n, "à l'instant");
  else if (s < 60) snprintf(b, n, "il y a %u s", (unsigned)s);
  else if (s < 3600) snprintf(b, n, "il y a %u min", (unsigned)(s / 60));
  else if (s < 86400) snprintf(b, n, "il y a %u h", (unsigned)(s / 3600));
  else snprintf(b, n, "il y a %u j", (unsigned)(s / 86400));
}

static void fmt_uptime(char* b, size_t n, uint32_t s) {
  if (s >= 86400) snprintf(b, n, "%u j %u h", (unsigned)(s / 86400), (unsigned)(s % 86400 / 3600));
  else if (s >= 3600) snprintf(b, n, "%u h %u min", (unsigned)(s / 3600), (unsigned)(s % 3600 / 60));
  else snprintf(b, n, "%u min", (unsigned)(s / 60));
}

static lv_color_t type_color(int t) {
  using namespace radio;
  switch (t) {
    case PT_TXT_MSG: case PT_GRP_TXT: case PT_GRP_DATA: return ui::color::accent;
    case PT_ADVERT: return ui::color::info;
    case PT_ACK: case PT_PATH: return ui::color::ok;
    case PT_TRACE: case PT_CONTROL: return ui::color::warn;
    case -1: return ui::color::danger;   // unreadable
    default: return ui::color::text_dim;
  }
}

lv_color_t radioui::snr_color(float snr) {
  return snr >= 0 ? ui::color::text : snr >= -7 ? ui::color::warn : ui::color::danger;
}

bool radioui::hash_name(const uint8_t* h, int n, bool relay, char* out, size_t len) {
  mesh_api::SelfInfo me = mesh_api::self();
  mesh_api::Contact c, best;
  int found = 0;
  float best_d = 0;
  for (int i = 0; i < mesh_api::contact_count(); i++) {
    if (!mesh_api::contact_at(i, c) || memcmp(c.pub_key, h, n)) continue;
    if (relay && c.type != mesh_api::TYPE_REPEATER && c.type != mesh_api::TYPE_ROOM) continue;
    float d = 1e18f;   // unknown position: after every known one
    if ((c.lat_e6 || c.lon_e6) && (me.lat != 0 || me.lon != 0)) {
      float y = c.lat_e6 / 1e6f - (float)me.lat, x = (c.lon_e6 / 1e6f - (float)me.lon) * 0.63f;   // cos(50.8 deg)
      d = x * x + y * y;
    }
    if (!found || d < best_d) { best = c; best_d = d; }
    found++;
  }
  if (!found) return false;
  if (found > 1) snprintf(out, len, "%s (1/%d)", best.name, found);
  else snprintf(out, len, "%s", best.name);
  return true;
}

static void hex(char* b, size_t n, const uint8_t* p, int len) {
  size_t j = 0;
  for (int i = 0; i < len && j + 3 <= n; i++) j += snprintf(b + j, n - j, "%02X", p[i]);
  b[j < n ? j : n - 1] = 0;
}

// ============================ local widgets ============================
// shortcut: built here until the shared kit (ui.h) offers tiles, chips and key/value lines.

lv_obj_t* radioui::plain(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

lv_obj_t* radioui::text(lv_obj_t* parent, const char* s, const lv_font_t* f, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

// Joins the focus group; the list scrolls to keep it visible (LVGL does not by default).
lv_obj_t* radioui::focusable(lv_obj_t* o) {
  lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  if (lv_obj_get_group(o) != ui::group()) lv_group_add_obj(ui::group(), o);
  return o;
}

// Ellipsis instead of wrapping; LVGL only truncates a label whose height is fixed.
static lv_obj_t* one_line(lv_obj_t* l) {
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
  return l;
}

static void focus_style(lv_obj_t* o) {
  lv_obj_set_style_outline_width(o, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(o, ui::color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_bg_color(o, ui::color::surface2, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(o, ui::color::surface2, LV_STATE_PRESSED);
}

lv_obj_t* radioui::box(lv_obj_t* parent, bool scrolls) {
  lv_obj_t* c = plain(parent);
  lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(c, ui::color::surface, 0);
  lv_obj_set_style_radius(c, 10, 0);
  lv_obj_set_style_pad_hor(c, 10, 0);
  lv_obj_set_style_pad_ver(c, 8, 0);
  if (scrolls) {
    // Read-only blocks take focus only so the trackball can scroll through them.
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_outline_width(c, 1, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(c, ui::color::line, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(c, 0, LV_STATE_FOCUS_KEY);
    focusable(c);
  }
  return c;
}

static lv_obj_t* vstack(lv_obj_t* parent, int gap) {
  lv_obj_t* o = plain(parent);
  lv_obj_set_size(o, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(o, gap, 0);
  return o;
}

lv_obj_t* radioui::hstack(lv_obj_t* parent, int gap) {
  lv_obj_t* o = plain(parent);
  lv_obj_set_size(o, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(o, gap, 0);
  return o;
}

// Key on the left in a fixed column, value on the right; returns the value label.
static lv_obj_t* kv(lv_obj_t* parent, const char* key, const char* value) {
  lv_obj_t* r = hstack(parent, 8);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_t* k = text(r, key, ui::font_small, ui::color::text_dim);
  lv_obj_set_width(k, 76);
  lv_obj_set_style_pad_top(k, 1, 0);
  lv_obj_t* v = text(r, value, ui::font_body, ui::color::text);
  lv_obj_set_flex_grow(v, 1);
  lv_label_set_long_mode(v, LV_LABEL_LONG_WRAP);
  return v;
}

// Big value with a caption under it, sharing a row with its siblings.
static lv_obj_t* metric(lv_obj_t* parent, const char* caption, lv_obj_t** value_out) {
  lv_obj_t* m = vstack(parent, 0);
  lv_obj_set_width(m, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(m, 1);
  *value_out = text(m, "-", ui::font_title, ui::color::text);
  text(m, caption, ui::font_small, ui::color::text_dim);
  return m;
}

lv_obj_t* radioui::chip(lv_obj_t* parent, const char* label, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, LV_SIZE_CONTENT, 28);
  lv_obj_set_style_min_width(b, 28, 0);
  lv_obj_set_style_pad_hor(b, 8, 0);
  lv_obj_set_style_radius(b, 14, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface2, 0);
  lv_obj_set_style_outline_width(b, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(b, ui::color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_t* l = text(b, label, ui::font_small, ui::color::text);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  lv_group_add_obj(ui::group(), b);
  return b;
}

lv_obj_t* radioui::scroll_col(lv_obj_t* root, int pad, int gap) {
  lv_obj_t* c = ui::column(root);
  lv_obj_set_style_pad_all(c, pad, 0);
  lv_obj_set_style_pad_row(c, gap, 0);
  return c;
}

// ============================ pages ============================

static Page g_page, g_entry;
static lv_obj_t* g_root;
static lv_timer_t* g_timer;
static int g_hub_focus;

// Widgets of the page on screen; all reset to null on every page change.
static struct W {
  lv_obj_t* tool[P_QR + 1];                  // hub rows, by page
  lv_obj_t* capture;
  lv_obj_t *list, *pause, *pause_l, *filter_l, *status;
  lv_obj_t *rssi, *snr, *noise, *ppm, *busy, *busy_bar, *duty, *duty_bar, *counts;
  lv_chart_series_t *s_rssi, *s_snr;
  lv_obj_t *chart, *chart_empty;
  lv_obj_t *pw, *lt_score, *lt_pct, *lt_cells[LT_N], *lt_rtt, *lt_there, *lt_here, *lt_foot, *lt_btn_l, *lt_state, *lt_facts, *lt_batt, *lt_noise, *lt_up;
  lv_obj_t *g_rose, *g_needle, *g_btn, *g_course, *g_course_dir, *g_lat, *g_lon, *g_alt, *g_speed, *g_sats, *g_time, *g_hint;
} w;

static void refresh();

// ---------------- hub ----------------
static const struct Tool { Page page; const char* icon; const char* name; } kTools[] = {
    {P_SCAN, ui::icon::TOWER, "Qui m'entend"},  {P_PACKETS, LV_SYMBOL_LIST, "Paquets"},
    {P_SIGNAL, LV_SYMBOL_AUDIO, "Signal"},      {P_NEIGH, ui::icon::USERS, "Voisins"},
    {P_DAY, ui::icon::CHART, "Canal 24 h"},     {P_PICK, LV_SYMBOL_REFRESH, "Test de lien"},
    {P_REPORT, ui::icon::FLAG, "Rapport"},      {P_GPS, LV_SYMBOL_GPS, "GPS"},
};

static void tile_cb(lv_event_t* e) {
  Page p = (Page)(intptr_t)lv_event_get_user_data(e);
  g_hub_focus = p;
  go(p == P_PICK && g_lt.active ? P_LINK : p);
}

static void capture_cb(lv_event_t* e) {
  lv_obj_t* sw = (lv_obj_t*)lv_event_get_target(e);
  survey::set_capture(lv_obj_has_state(sw, LV_STATE_CHECKED));
  if (!survey::capturing()) lv_obj_remove_state(sw, LV_STATE_CHECKED);
  g_hub_focus = -1;
}

static void build_hub() {
  mesh_api::RadioStats r = mesh_api::radio();
  char f[16], bw[16], b[96];
  const radio::SubBand* band = radio::eu_subband(r.freq_mhz, r.bw_khz);
  if (band) snprintf(b, sizeof b, "Sous-bande %s · %s %%", band->name, dec(f, sizeof f, band->duty_pct, band->duty_pct < 1 ? 1 : 0));
  else snprintf(b, sizeof b, "Hors sous-bande UE");
  lv_obj_t* h = ui::header(g_root, "Radio", b);
  if (!band) lv_obj_set_style_text_color(lv_obj_get_child(h, -1), ui::color::warn, 0);
  lv_obj_t* col = ui::column(g_root);

  // Current settings, read-only here (Réglages edits them).
  snprintf(b, sizeof b, "%s MHz · SF%u · %s kHz · 4/%u · %d dBm", dec(f, sizeof f, r.freq_mhz, 3), r.sf,
           dec(bw, sizeof bw, r.bw_khz, r.bw_khz == (int)r.bw_khz ? 0 : 1), r.cr, r.tx_power_dbm);
  lv_obj_set_style_pad_hor(text(col, b, ui::font_small, ui::color::text_dim), 8, 0);

  lv_obj_t* focus = nullptr;
  for (auto& t : kTools) {
    w.tool[t.page] = focusable(ui::row(col, t.icon, t.name, " ", " ", tile_cb, (void*)(intptr_t)t.page));
    if (t.page == g_hub_focus) focus = w.tool[t.page];
    if (t.page == P_PACKETS) {
      w.capture = ui::row_switch(col, LV_SYMBOL_SD_CARD, "Capture sur carte SD", " ", survey::capturing(), capture_cb, nullptr);
      if (g_hub_focus < 0) focus = lv_obj_get_parent(w.capture);
    }
  }
  if (focus) lv_group_focus_obj(focus);
}

static void hub_row(Page p, const char* value, const char* detail) {
  ui::row_set_value(w.tool[p], value);
  ui::row_set_detail(w.tool[p], detail);
}

static void refresh_hub() {
  char b[96], v[24], x[16];
  uint32_t now = radio::clock_ms();
  for (Page p : {P_SCAN, P_NEIGH, P_DAY, P_REPORT}) {
    survey::summary(p, v, sizeof v, b, sizeof b);
    hub_row(p, v, b);
  }
  survey::summary(P_PACKETS, v, sizeof v, b, sizeof b);
  ui::row_set_detail(lv_obj_get_parent(w.capture), b);
  if (!survey::capturing()) lv_obj_remove_state(w.capture, LV_STATE_CHECKED);   // stopped on a write error
  // packets
  radio::fmt_int(v, sizeof v, g_heard);
  if (g_paused) snprintf(b, sizeof b, "En pause");
  else if (!g_heard) snprintf(b, sizeof b, "En écoute");
  else {
    char ago[24];
    fmt_ago(ago, sizeof ago, (now - g_last_ms) / 1000);
    snprintf(b, sizeof b, "%s %s", g_last_type == 0xFF ? "Illisible" : radio::type_name(g_last_type), ago);
  }
  hub_row(P_PACKETS, v, b);
  // signal
  v[0] = 0;
  if (g_heard) {
    snprintf(v, sizeof v, "%s dBm", dec(x, sizeof x, g_last_rssi, 0));
    snprintf(b, sizeof b, "SNR %s dB · %d/min", dec(x, sizeof x, g_last_snr, 1), g_st->hist.packets_last_minute(now));
  } else {
    snprintf(b, sizeof b, "Rien reçu");
  }
  hub_row(P_SIGNAL, v, b);
  // link test
  int done = g_lt.sent - (g_lt.waiting ? 1 : 0);
  v[0] = 0;
  if (g_lt.active && done) snprintf(v, sizeof v, "%d/%d", g_lt.ok, done);
  hub_row(P_PICK, v, g_lt.active ? g_lt.name : "Choisir un répéteur");
  // gps
  gps::Fix fx = gps::fix();
  v[0] = 0;
  if (!gps::present()) snprintf(b, sizeof b, "Aucun module détecté");
  else if (!gps::enabled()) snprintf(b, sizeof b, "Éteint, ouvrir pour l'allumer");
  else if (!fx.valid) {
    int s = radio::gps_sats_in_view();
    if (s >= 0) snprintf(b, sizeof b, "Recherche : %d satellite%s en vue", s, s > 1 ? "s" : "");
    else snprintf(b, sizeof b, "Recherche, placez-vous à ciel ouvert");
  } else {
    snprintf(v, sizeof v, "%u sat.", fx.sats);
    char la[16], lo[16];
    snprintf(b, sizeof b, "%s, %s", dec(la, sizeof la, fx.lat, 4), dec(lo, sizeof lo, fx.lon, 4));
  }
  hub_row(P_GPS, v, b);
}

// ---------------- packet monitor ----------------
static void row_cb(lv_event_t* e) {
  uint32_t seq = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
  if (g_seq - seq > LOG_N) return;
  g_st->detail = g_st->log[seq % LOG_N];
  go(P_DETAIL);
}

static void pause_cb(lv_event_t*) {
  g_paused = !g_paused;
  if (!g_paused) g_missed = 0;
  refresh();
}

static void filter_cb(lv_event_t*) { go(P_FILTER); }

// Up to LIST_MAX rows of 6 objects: shared styles keep each row light on internal RAM.
static constexpr int LIST_MAX = 24;
static lv_style_t* row_style() {
  static lv_style_t st[3];
  static int themed = -1;
  if (themed != ui::theme::generation()) {
    themed = ui::theme::generation();
    for (auto& s : st) lv_style_reset(&s);
    lv_style_set_width(&st[0], lv_pct(100));
    lv_style_set_height(&st[0], 28);
    lv_style_set_pad_hor(&st[0], 8);
    lv_style_set_pad_column(&st[0], 8);
    lv_style_set_radius(&st[0], 6);
    lv_style_set_bg_opa(&st[0], LV_OPA_COVER);
    lv_style_set_bg_color(&st[0], ui::color::bg);
    lv_style_set_layout(&st[0], LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&st[0], LV_FLEX_FLOW_ROW);
    lv_style_set_flex_cross_place(&st[0], LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(&st[0], LV_FLEX_ALIGN_CENTER);
    lv_style_set_bg_color(&st[1], ui::color::surface2);
    lv_style_set_outline_width(&st[2], 2);
    lv_style_set_outline_color(&st[2], ui::color::accent);
  }
  return st;
}

static bool focus_in_list() {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  return f && w.list && lv_obj_get_parent(f) == w.list;
}

static void fill_list() {
  lv_obj_clean(w.list);
  int shown = 0;
  {
    for (uint32_t k = 0; k < (uint32_t)LOG_N && k < g_seq && shown < LIST_MAX; k++) {
      const Entry& e = g_st->log[(g_seq - 1 - k) % LOG_N];
      Frame f;
      bool ok = radio::decode(e.raw, e.len, f);
      if (g_filter >= 0 && (!ok || f.type != g_filter)) continue;
      shown++;
      lv_obj_t* r = plain(w.list);
      lv_obj_add_style(r, &row_style()[0], 0);
      lv_obj_add_style(r, &row_style()[1], LV_STATE_FOCUSED);
      lv_obj_add_style(r, &row_style()[1], LV_STATE_PRESSED);
      lv_obj_add_style(r, &row_style()[2], LV_STATE_FOCUS_KEY);
      lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_event_cb(r, row_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)e.seq);
      focusable(r);

      char b[48], s[16];
      fmt_when(b, sizeof b, e);
      lv_obj_set_width(text(r, b, ui::font_small, ui::color::text_faint), 50);
      lv_obj_t* dot = plain(r);
      lv_obj_set_size(dot, 6, 6);
      lv_obj_set_style_radius(dot, 3, 0);
      lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(dot, type_color(ok ? f.type : -1), 0);
      lv_obj_set_width(text(r, ok ? radio::type_name(f.type) : "Illisible", ui::font_body, ui::color::text), 74);
      // What matters most per type: who advertised, else how it travelled.
      radio::Advert ad;
      if (ok && f.type == radio::PT_ADVERT && radio::decode_advert(f.payload, f.payload_len, ad) && ad.name[0])
        snprintf(b, sizeof b, "%s", ad.name);
      else if (!ok) snprintf(b, sizeof b, "%u octets", e.len);
      else if (radio::is_flood(f.route) && !f.hops) snprintf(b, sizeof b, "Sans relais");
      else if (radio::is_flood(f.route)) snprintf(b, sizeof b, f.hops == 1 ? "1 saut" : "%u sauts", f.hops);
      else snprintf(b, sizeof b, "Direct");
      lv_obj_t* info = one_line(text(r, b, ui::font_small, ui::color::text_dim));
      lv_obj_set_flex_grow(info, 1);
      snprintf(b, sizeof b, "%s dB", dec(s, sizeof s, e.snr, 1));
      lv_obj_t* snr = text(r, b, ui::font_small, snr_color(e.snr));
      lv_obj_set_style_text_align(snr, LV_TEXT_ALIGN_RIGHT, 0);
      lv_obj_set_width(snr, 48);
    }
  }
  if (!shown) {
    if (g_filter >= 0) {
      ui::empty_state(w.list, LV_SYMBOL_LIST, "Aucun paquet de ce type",
                      "Rien de ce type parmi les derniers paquets. Changez de filtre pour tout voir.");
    } else {
      char hint[120], f[16];
      snprintf(hint, sizeof hint, "La radio écoute sur %s MHz. Les trames s'afficheront ici dès leur arrivée.",
               dec(f, sizeof f, mesh_api::radio().freq_mhz, 3));
      ui::empty_state(w.list, LV_SYMBOL_AUDIO, g_paused ? "En pause" : "Aucun paquet pour l'instant", hint);
    }
  }
  g_log_dirty = false;
}

static void build_packets() {
  lv_obj_t* h = ui::header(g_root, "Paquets");
  w.status = text(h, "", ui::font_small, ui::color::text_faint);
  char b[40];
  snprintf(b, sizeof b, "%s " LV_SYMBOL_DOWN, g_filter < 0 ? "Tous" : radio::type_name(g_filter));
  lv_obj_t* fc = chip(h, b, filter_cb);
  w.filter_l = lv_obj_get_child(fc, 0);
  w.pause = chip(h, LV_SYMBOL_PAUSE, pause_cb);
  w.pause_l = lv_obj_get_child(w.pause, 0);
  w.list = scroll_col(g_root, 4, 2);
  fill_list();
  if (lv_obj_get_child_count(w.list) && !g_paused && lv_obj_has_flag(lv_obj_get_child(w.list, 0), LV_OBJ_FLAG_CLICKABLE))
    lv_group_focus_obj(lv_obj_get_child(w.list, 0));
}

static void refresh_packets() {
  bool frozen = focus_in_list() && lv_group_get_focused(ui::group()) != lv_obj_get_child(w.list, 0);
  if (g_log_dirty && !frozen) {
    bool top = focus_in_list();
    if (top) lv_group_focus_obj(w.pause);   // park focus so deleting rows does not walk it down the list
    fill_list();
    if (top && lv_obj_get_child_count(w.list)) lv_group_focus_obj(lv_obj_get_child(w.list, 0));
  }
  char b[40];
  if (g_paused) snprintf(b, sizeof b, g_missed ? "%u manqués" : "En pause", (unsigned)g_missed);
  else if (g_log_dirty) snprintf(b, sizeof b, "Nouveaux " LV_SYMBOL_UP);
  else b[0] = 0;
  lv_label_set_text(w.status, b);
  lv_obj_set_style_text_color(w.status, g_paused ? ui::color::warn : ui::color::accent, 0);
  lv_label_set_text(w.pause_l, g_paused ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
  lv_obj_set_style_bg_color(w.pause, g_paused ? ui::color::accent : ui::color::surface2, 0);
  lv_obj_set_style_text_color(w.pause_l, g_paused ? ui::color::on_accent : ui::color::text, 0);
}

static void filter_pick_cb(lv_event_t* e) {
  g_filter = (int)(intptr_t)lv_event_get_user_data(e);
  go(P_PACKETS);
}

static void build_filter() {
  ui::header(g_root, "Filtrer par type");
  lv_obj_t* col = ui::column(g_root);
  char n[16];
  lv_obj_t* focus = focusable(ui::row(col, g_filter < 0 ? LV_SYMBOL_OK : nullptr, "Tous les types", nullptr,
                            radio::fmt_int(n, sizeof n, g_heard), filter_pick_cb, (void*)(intptr_t)-1));
  ui::section(col, "Entendus depuis le démarrage");
  for (int t = 0; t < radio::PT_COUNT; t++) {
    if (!g_type_n[t]) continue;
    lv_obj_t* r = focusable(ui::row(col, g_filter == t ? LV_SYMBOL_OK : nullptr, radio::type_name(t), radio::type_long(t),
                          radio::fmt_int(n, sizeof n, g_type_n[t]), filter_pick_cb, (void*)(intptr_t)t));
    if (g_filter == t) focus = r;
  }
  lv_group_focus_obj(focus);
}

static char g_map_arg[48];
static void map_cb(lv_event_t*) { ui::open("map", g_map_arg); }

static void build_detail() {
  const Entry& e = g_st->detail;
  Frame f;
  bool ok = radio::decode(e.raw, e.len, f);
  char when[16], b[96], x[16], y[16];
  fmt_when(when, sizeof when, e);
  ui::header(g_root, ok ? radio::type_name(f.type) : "Trame illisible", when);
  lv_obj_t* col = scroll_col(g_root, 8, 8);
  mesh_api::RadioStats r = mesh_api::radio();

  lv_obj_t* card = box(col, true);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(card, 3, 0);
  text(card, ok ? radio::type_long(f.type) : "En-tête ou chemin invalide.", ui::font_small, ui::color::text_dim);
  snprintf(b, sizeof b, "%s dBm · SNR %s dB", dec(x, sizeof x, e.rssi, 0), dec(y, sizeof y, e.snr, 1));
  kv(card, "Signal", b);
  if (ok) {
    radio::Advert ad;
    if (f.type == radio::PT_ADVERT && radio::decode_advert(f.payload, f.payload_len, ad)) {
      if (ad.name[0]) kv(card, "Nœud", ad.name);
      if (ad.has_pos) {
        snprintf(b, sizeof b, "%s, %s", dec(x, sizeof x, ad.lat, 5), dec(y, sizeof y, ad.lon, 5));
        kv(card, "Position", b);
      }
    } else if ((f.type <= radio::PT_TXT_MSG || f.type == radio::PT_PATH) && f.payload_len >= 2) {
      char a[40] = "", c[40] = "";
      bool na = hash_name(f.payload + 1, 1, false, a, sizeof a), nc = hash_name(f.payload, 1, false, c, sizeof c);
      snprintf(b, sizeof b, "%02X%s%s → %02X%s%s", f.payload[1], na ? " " : "", a, f.payload[0], nc ? " " : "", c);
      kv(card, "De → à", b);
    } else if ((f.type == radio::PT_GRP_TXT || f.type == radio::PT_GRP_DATA) && f.payload_len >= 1) {
      snprintf(b, sizeof b, "empreinte %02X", f.payload[0]);
      kv(card, "Canal", b);
    }
    snprintf(b, sizeof b, "%s", radio::route_name(f.route));
    if (f.transport) snprintf(b + strlen(b), sizeof b - strlen(b), " · zone %04X", f.codes[0]);
    kv(card, "Route", b);
    if (f.hops) snprintf(b, sizeof b, "%u", f.hops);
    else snprintf(b, sizeof b, radio::is_flood(f.route) ? "Aucun, entendu de l'émetteur" : "Aucun");
    kv(card, "Sauts", b);
    snprintf(b, sizeof b, "%u octets · charge utile %d", e.len, f.payload_len);
    kv(card, "Taille", b);
  } else {
    snprintf(b, sizeof b, "%u octets", e.len);
    kv(card, "Taille", b);
  }
  snprintf(b, sizeof b, "%u ms à SF%u", (unsigned)radio::meshcore_airtime_ms(e.len, r.sf, r.bw_khz, r.cr), r.sf);
  kv(card, "Antenne", b);
  radio::Advert ad;
  if (ok && f.type == radio::PT_ADVERT && radio::decode_advert(f.payload, f.payload_len, ad) && ad.has_pos) {
    snprintf(g_map_arg, sizeof g_map_arg, "at:%.5f,%.5f", ad.lat, ad.lon);
    lv_obj_set_width(ui::button(col, LV_SYMBOL_GPS "  Voir sur la carte", false, map_cb, nullptr), lv_pct(100));
  }

  if (ok && f.hops) {
    // A trace's path holds the SNR each relay measured (int8, x4), not hashes (Mesh.cpp).
    bool trace = f.type == radio::PT_TRACE;
    if (trace) snprintf(b, sizeof b, "SNR mesuré à chaque saut");
    else snprintf(b, sizeof b, "Chemin · empreintes de %u octet%s", f.hash_size, f.hash_size > 1 ? "s" : "");
    ui::section(col, b);
    lv_obj_t* pc = box(col, true);
    lv_obj_set_flex_flow(pc, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(pc, 4, 0);
    for (int i = 0; i < f.hops; i++) {
      const uint8_t* hsh = f.path + i * f.hash_size;
      lv_obj_t* hr = hstack(pc, 8);
      snprintf(b, sizeof b, "%d", i + 1);
      lv_obj_set_width(text(hr, b, ui::font_small, ui::color::text_faint), 12);
      if (trace) {
        float s = (int8_t)hsh[0] / 4.0f;
        snprintf(b, sizeof b, "%s dB", dec(x, sizeof x, s, 2));
        text(hr, b, ui::font_body, snr_color(s));
        continue;
      }
      hex(x, sizeof x, hsh, f.hash_size);
      lv_obj_t* hl = text(hr, x, ui::font_mono, ui::color::text_dim);
      lv_obj_set_width(hl, 8 * 2 * f.hash_size + 4);
      char nm[48];
      bool known = hash_name(hsh, f.hash_size, true, nm, sizeof nm);
      lv_obj_t* nl = one_line(text(hr, known ? nm : "Inconnu", ui::font_body, known ? ui::color::text : ui::color::text_faint));
      lv_obj_set_flex_grow(nl, 1);
    }
  }

  snprintf(b, sizeof b, "Octets bruts (%u)", e.len);
  ui::section(col, b);
  // 8 bytes per line, 8 lines per block so the trackball can scroll block by block.
  for (int off = 0; off < e.len; off += 64) {
    lv_obj_t* hb = box(col, true);
    static char dump[8 * 48];
    size_t j = 0;
    for (int line = off; line < e.len && line < off + 64; line += 8) {
      j += snprintf(dump + j, sizeof dump - j, "%s%03X ", line > off ? "\n" : "", line);
      for (int k = 0; k < 8; k++)
        j += snprintf(dump + j, sizeof dump - j, line + k < e.len ? " %02X" : "   ", e.raw[line + k]);
      j += snprintf(dump + j, sizeof dump - j, "  ");
      for (int k = 0; k < 8 && line + k < e.len; k++) {
        uint8_t c = e.raw[line + k];
        dump[j++] = c >= 0x20 && c < 0x7F ? (char)c : '.';
      }
      dump[j] = 0;
    }
    lv_obj_t* l = text(hb, dump, ui::font_mono, ui::color::text_dim);
    lv_obj_set_style_text_line_space(l, 3, 0);
  }
  lv_group_focus_obj(card);
}

// ---------------- signal ----------------
// Caption and value over a thin bar (0-1000 per mille of the limit).
static void gauge(lv_obj_t* parent, const char* caption, lv_obj_t** value, lv_obj_t** bar) {
  lv_obj_t* g = vstack(parent, 4);
  lv_obj_set_width(g, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(g, 1);
  lv_obj_t* r = hstack(g, 6);
  lv_obj_set_flex_grow(text(r, caption, ui::font_small, ui::color::text_dim), 1);
  *value = text(r, "", ui::font_small, ui::color::text);
  *bar = lv_bar_create(g);
  lv_obj_set_size(*bar, lv_pct(100), 5);
  lv_obj_set_style_bg_color(*bar, ui::color::surface2, 0);
  lv_obj_set_style_bg_opa(*bar, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(*bar, 3, 0);
  lv_obj_set_style_radius(*bar, 3, LV_PART_INDICATOR);
  lv_bar_set_range(*bar, 0, 1000);
}

static void set_gauge(lv_obj_t* bar, float frac) {
  lv_bar_set_value(bar, (int32_t)fminf(fmaxf(frac, 0) * 1000, 1000), LV_ANIM_OFF);
  lv_obj_set_style_bg_color(bar, frac >= 0.9f ? ui::color::danger : frac >= 0.6f ? ui::color::warn : ui::color::ok,
                            LV_PART_INDICATOR);
}
static void build_signal() {
  ui::header(g_root, "Signal", "10 dernières minutes");
  lv_obj_t* col = scroll_col(g_root, 8, 6);
  lv_obj_t* row = hstack(col, 4);
  metric(row, "RSSI dBm", &w.rssi);
  metric(row, "SNR dB", &w.snr);
  metric(row, "Bruit dBm", &w.noise);
  metric(row, "Par minute", &w.ppm);
  lv_obj_set_style_text_color(w.rssi, ui::color::accent, 0);   // the values are the chart legend
  lv_obj_set_style_text_color(w.snr, ui::color::info, 0);

  lv_obj_t* cc = box(col, false);
  lv_obj_set_style_pad_all(cc, 6, 0);
  w.chart = lv_chart_create(cc);
  lv_obj_set_size(w.chart, lv_pct(100), 64);
  lv_obj_set_style_bg_opa(w.chart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(w.chart, 0, 0);
  lv_obj_set_style_pad_all(w.chart, 0, 0);
  lv_obj_set_style_line_color(w.chart, ui::color::surface2, LV_PART_MAIN);
  lv_obj_set_style_line_width(w.chart, 2, LV_PART_ITEMS);
  lv_obj_set_style_size(w.chart, 3, 3, LV_PART_INDICATOR);   // a lone packet has no line to show it
  lv_chart_set_type(w.chart, LV_CHART_TYPE_LINE);
  lv_chart_set_div_line_count(w.chart, 4, 0);
  lv_chart_set_point_count(w.chart, radio::History::BUCKETS);
  lv_chart_set_range(w.chart, LV_CHART_AXIS_PRIMARY_Y, -130, -40);
  lv_chart_set_range(w.chart, LV_CHART_AXIS_SECONDARY_Y, -20, 15);
  lv_chart_set_update_mode(w.chart, LV_CHART_UPDATE_MODE_SHIFT);
  w.s_rssi = lv_chart_add_series(w.chart, ui::color::accent, LV_CHART_AXIS_PRIMARY_Y);
  w.s_snr = lv_chart_add_series(w.chart, ui::color::info, LV_CHART_AXIS_SECONDARY_Y);
  w.chart_empty = text(cc, "Rien reçu ces 10 dernières minutes", ui::font_small, ui::color::text_faint);
  lv_obj_add_flag(w.chart_empty, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_center(w.chart_empty);

  lv_obj_t* gauges = hstack(col, 12);
  gauge(gauges, "Émission, 1 h", &w.duty, &w.duty_bar);
  gauge(gauges, "Canal occupé", &w.busy, &w.busy_bar);
  w.counts = text(col, "", ui::font_small, ui::color::text_faint);
  lv_obj_set_width(w.counts, lv_pct(100));
  lv_label_set_long_mode(w.counts, LV_LABEL_LONG_WRAP);
}

static void refresh_signal() {
  uint32_t now = radio::clock_ms();
  char b[96], v[16], x[16], y[16];
  mesh_api::RadioStats r = mesh_api::radio();
  lv_label_set_text(w.rssi, g_heard ? dec(v, sizeof v, g_last_rssi, 0) : "-");
  lv_label_set_text(w.snr, g_heard ? dec(v, sizeof v, g_last_snr, 1) : "-");
  int nf = radio::noise_floor_dbm();
  snprintf(v, sizeof v, "%d", nf);
  lv_label_set_text(w.noise, nf ? v : "-");
  snprintf(v, sizeof v, "%d", g_st->hist.packets_last_minute(now));
  lv_label_set_text(w.ppm, v);

  bool any = false;
  for (int i = 0; i < radio::History::BUCKETS; i++) {
    float rs, sn;
    int n;
    bool has = g_st->hist.bucket(now, i, rs, sn, n);
    any |= has;
    lv_chart_set_value_by_id(w.chart, w.s_rssi, i, has ? (int32_t)lroundf(rs) : LV_CHART_POINT_NONE);
    lv_chart_set_value_by_id(w.chart, w.s_snr, i, has ? (int32_t)lroundf(sn) : LV_CHART_POINT_NONE);
  }
  lv_chart_refresh(w.chart);
  if (any) lv_obj_add_flag(w.chart_empty, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_remove_flag(w.chart_empty, LV_OBJ_FLAG_HIDDEN);

  g_st->hist.tx_total(now, radio::tx_airtime_total_ms());
  float duty = g_st->hist.tx_duty_pct(now);
  const radio::SubBand* band = radio::eu_subband(r.freq_mhz, r.bw_khz);
  float limit = band ? band->duty_pct : 1.0f;   // outside the listed bands, assume the strict 1 %
  snprintf(b, sizeof b, "%s / %s %%", dec(v, sizeof v, duty, duty < 10 ? 1 : 0), dec(x, sizeof x, limit, limit < 1 ? 1 : 0));
  lv_label_set_text(w.duty, b);
  set_gauge(w.duty_bar, duty / limit);
  float busy = g_st->hist.rx_busy_pct(now);
  snprintf(b, sizeof b, "%s %%", dec(v, sizeof v, busy, busy < 10 ? 1 : 0));
  lv_label_set_text(w.busy, b);
  set_gauge(w.busy_bar, busy / 100);   // a channel past 60 % busy collides a lot
  snprintf(b, sizeof b, "%s reçus · %s émis · %s erreurs", radio::fmt_int(v, sizeof v, r.packets_rx),
           radio::fmt_int(x, sizeof x, r.packets_tx), radio::fmt_int(y, sizeof y, r.rx_errors));
  lv_label_set_text(w.counts, b);
}

// ---------------- link test ----------------
static void small_metric(lv_obj_t* parent, const char* caption, lv_obj_t** value_out) {
  lv_obj_t* m = vstack(parent, 0);
  lv_obj_set_width(m, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(m, 1);
  *value_out = text(m, "-", ui::font_body, ui::color::text_dim);
  text(m, caption, ui::font_small, ui::color::text_faint);
}
static void pick_cb(lv_event_t* e) {
  uint32_t prefix = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
  uint8_t key[4];
  memcpy(key, &prefix, 4);
  mesh_api::Contact c;   // the contact table may have been reordered since the list was built
  if (!mesh_api::contact_find(key, 4, c)) { ui::toast("Ce répéteur n'est plus dans vos contacts.", ui::Toast::Warn); return; }
  lt_start(c, "");
  go(P_LINK);
}

static void build_pick() {
  ui::header(g_root, "Test de lien");
  lv_obj_t* col = ui::column(g_root);
  int n = 0;
  uint32_t now = mesh_api::now();
  for (int pass = 0; pass < 2; pass++) {   // repeaters first, then room servers
    for (int i = 0; i < mesh_api::contact_count(); i++) {
      mesh_api::Contact c;
      if (!mesh_api::contact_at(i, c)) continue;
      if (c.type != (pass ? mesh_api::TYPE_ROOM : mesh_api::TYPE_REPEATER)) continue;
      if (!n) ui::section(col, "Choisissez un répéteur à interroger");
      char det[64], ago[24];
      const char* route = c.path_len < 0 ? "Chemin inconnu" : c.path_len == 0 ? "Direct" : nullptr;
      char hops[16];
      if (!route) { snprintf(hops, sizeof hops, c.path_len == 1 ? "1 saut" : "%d sauts", c.path_len); route = hops; }
      fmt_ago(ago, sizeof ago, now > c.last_heard ? now - c.last_heard : 0);
      snprintf(det, sizeof det, "%s · %s", route, ago);
      uint32_t prefix;
      memcpy(&prefix, c.pub_key, 4);
      focusable(ui::row(col, pass ? LV_SYMBOL_HOME : LV_SYMBOL_WIFI, c.name, det, nullptr, pick_cb, (void*)(uintptr_t)prefix));
      n++;
    }
  }
  if (!n)
    ui::empty_state(col, LV_SYMBOL_WIFI, "Aucun répéteur connu",
                    "Les répéteurs apparaissent dans vos contacts dès que leur annonce est reçue.");
}

static void lt_again(const char* password) {
  mesh_api::Contact c;
  if (mesh_api::contact_find(g_lt.key, 32, c)) lt_start(c, password);
  else ui::toast("Ce répéteur n'est plus dans vos contacts.", ui::Toast::Warn);
  go(P_LINK);
}

static void restart_cb(lv_event_t*) {
  if (g_lt.running || g_lt.login) { lt_stop(); refresh(); }
  else lt_again("");
}

static void password_apply(void*) {
  if (!w.pw) return;
  char pw[16];
  snprintf(pw, sizeof pw, "%s", lv_textarea_get_text(w.pw));
  lt_again(pw);
}

// Rebuilding the page deletes the text field, which is still running this event: do it after.
static void password_cb(lv_event_t*) {
  if (lv_indev_active()) lv_indev_wait_release(lv_indev_active());   // else Enter clicks the next page too
  lv_async_call(password_apply, nullptr);
}

static void build_link() {
  lv_obj_t* h = ui::header(g_root, g_lt.name);
  if (g_lt.locked) {
    lv_obj_t* p = ui::page(g_root);
    text(p, "Connexion requise", ui::font_body_strong, ui::color::text);
    lv_obj_t* why = text(p, "Le répéteur ne répond pas. Saisissez son mot de passe (vide s'il n'en a pas) ou rapprochez-vous.",
                         ui::font_small, ui::color::text_dim);
    lv_obj_set_width(why, lv_pct(100));
    lv_label_set_long_mode(why, LV_LABEL_LONG_WRAP);
    w.pw = ui::textarea(p, "Mot de passe", true);
    lv_textarea_set_password_mode(w.pw, true);
    lv_textarea_set_max_length(w.pw, 15);
    lv_obj_add_event_cb(w.pw, password_cb, LV_EVENT_READY, nullptr);
    ui::button(p, "Se connecter", true, password_cb, nullptr);
    lv_group_focus_obj(w.pw);
    return;
  }
  lv_obj_t* btn = chip(h, "", restart_cb);
  w.lt_btn_l = lv_obj_get_child(btn, 0);
  lv_obj_t* col = scroll_col(g_root, 8, 8);

  lv_obj_t* card = box(col, false);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(card, 6, 0);
  lv_obj_t* top = hstack(card, 8);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  w.lt_score = text(top, "", ui::font_display, ui::color::text);
  w.lt_state = text(top, "", ui::font_small, ui::color::text_dim);
  lv_obj_set_style_pad_bottom(w.lt_state, 5, 0);
  lv_obj_set_flex_grow(w.lt_state, 1);
  w.lt_pct = text(top, "", ui::font_title, ui::color::text);
  lv_obj_set_style_pad_bottom(w.lt_pct, 2, 0);
  lv_obj_t* cells = hstack(card, 3);
  for (int i = 0; i < LT_N; i++) {
    lv_obj_t* c = plain(cells);
    lv_obj_set_size(c, 11, 10);
    lv_obj_set_style_radius(c, 2, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    w.lt_cells[i] = c;
  }

  lv_obj_t* m = hstack(col, 4);
  metric(m, "Aller-retour", &w.lt_rtt);
  metric(m, "SNR aller", &w.lt_there);
  metric(m, "SNR retour", &w.lt_here);
  w.lt_facts = hstack(col, 4);
  small_metric(w.lt_facts, "Batterie", &w.lt_batt);
  small_metric(w.lt_facts, "Bruit du relais", &w.lt_noise);
  small_metric(w.lt_facts, "Allumé depuis", &w.lt_up);
  w.lt_foot = text(col, "", ui::font_small, ui::color::text_faint);
  lv_obj_set_width(w.lt_foot, lv_pct(100));
  lv_label_set_long_mode(w.lt_foot, LV_LABEL_LONG_WRAP);
  lv_group_focus_obj(btn);
}

static void refresh_link() {
  if (g_lt.locked != (w.pw != nullptr)) { go(P_LINK); return; }
  if (g_lt.locked) { g_lt_dirty = false; return; }
  char b[128], v[16], x[16];
  int done = g_lt.sent - (g_lt.waiting ? 1 : 0);
  snprintf(b, sizeof b, "%d/%d", g_lt.ok, done);
  lv_label_set_text(w.lt_score, b);
  if (done) {
    int pct = g_lt.ok * 100 / done;
    snprintf(b, sizeof b, "%d %%", pct);
    lv_label_set_text(w.lt_pct, b);
    lv_obj_set_style_text_color(w.lt_pct, pct >= 80 ? ui::color::ok : pct >= 50 ? ui::color::warn : ui::color::danger, 0);
  } else {
    lv_label_set_text(w.lt_pct, "");
  }
  for (int i = 0; i < LT_N; i++) {
    bool cur = g_lt.waiting && i == g_lt.sent - 1;
    lv_color_t c = cur ? ui::color::accent : g_lt.res[i] == LT_OK ? ui::color::ok
                 : g_lt.res[i] == LT_LOST ? ui::color::danger : ui::color::surface2;
    lv_obj_set_style_bg_color(w.lt_cells[i], c, 0);
  }
  if (g_lt.ok) {
    snprintf(b, sizeof b, "%u ms", (unsigned)(g_lt.rtt_sum / g_lt.ok));
    lv_label_set_text(w.lt_rtt, b);
    snprintf(b, sizeof b, "%s dB", dec(v, sizeof v, g_lt.snr_there, 1));
    lv_label_set_text(w.lt_there, b);
    lv_obj_set_style_text_color(w.lt_there, snr_color(g_lt.snr_there), 0);
    snprintf(b, sizeof b, "%s dB", dec(x, sizeof x, g_lt.snr_here, 1));
    lv_label_set_text(w.lt_here, b);
    lv_obj_set_style_text_color(w.lt_here, snr_color(g_lt.snr_here), 0);
  }
  if (g_lt.have_status) {
    snprintf(b, sizeof b, "%s V", dec(v, sizeof v, g_lt.st.batt_mv / 1000.0, 2));
    lv_label_set_text(w.lt_batt, b);
    snprintf(b, sizeof b, "%d dBm", g_lt.st.noise_floor);
    lv_label_set_text(w.lt_noise, b);
    fmt_uptime(b, sizeof b, g_lt.st.uptime_s);
    lv_label_set_text(w.lt_up, b);
  }
  if (!g_lt.running && !g_lt.login && !g_lt.ok && g_lt.sent >= LT_GIVE_UP && g_lt.sent < g_lt.total)
    snprintf(b, sizeof b, "Arrêté après %d requêtes sans réponse.", g_lt.sent);
  else if (g_lt.path_len < 0) snprintf(b, sizeof b, "Chemin inconnu : chaque requête est diffusée partout, %d seulement.", g_lt.total);
  else if (g_lt.path_len > 0) snprintf(b, sizeof b, "Via %d relais : les SNR sont ceux du dernier saut.", g_lt.path_len);
  else snprintf(b, sizeof b, "%d requêtes d'état, espacées de 2,5 s.", g_lt.total);
  lv_label_set_text(w.lt_foot, b);
  bool busy = g_lt.running || g_lt.login;
  lv_label_set_text(w.lt_state, g_lt.login ? "connexion…" : g_lt.running ? "réponses · en cours" : "réponses · terminé");
  lv_label_set_text(w.lt_btn_l, busy ? "Arrêter" : "Relancer");
  for (int i = 0; i < LT_N; i++) {   // the login can learn a path and raise the total: show them again
    if (i < g_lt.total) lv_obj_remove_flag(w.lt_cells[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(w.lt_cells[i], LV_OBJ_FLAG_HIDDEN);
  }
  g_lt_dirty = false;
}

// ---------------- gps ----------------
static void gps_on_cb(lv_event_t*) {
  gps::set_enabled(true);
  go(P_GPS);
}

static void use_fix_cb(lv_event_t*) {
  gps::Fix fx = gps::fix();
  if (!fx.valid) { ui::toast("Pas de position GPS pour l'instant.", ui::Toast::Warn); return; }
  mesh_api::set_position(fx.lat, fx.lon);
  ui::toast("Position enregistrée. Elle partira avec votre prochaine annonce.", ui::Toast::Ok);
  refresh();
}

static void build_gps() {
  ui::header(g_root, "GPS");
  if (!gps::present()) {
    ui::empty_state(ui::column(g_root), LV_SYMBOL_GPS, "Aucun GPS détecté", "Le module GPS ne répond pas sur ce T-Deck.");
    return;
  }
  if (!gps::enabled()) {
    lv_obj_t* col = ui::column(g_root);
    ui::empty_state(col, LV_SYMBOL_GPS, "Le GPS est éteint", "Allumez-le pour connaître votre position. Il consomme un peu plus de batterie.");
    lv_obj_t* r = hstack(col, 0);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(r, 8, 0);
    ui::button(r, "Allumer le GPS", true, gps_on_cb, nullptr);
    return;
  }
  lv_obj_t* col = scroll_col(g_root, 8, 8);
  lv_obj_t* top = hstack(col, 12);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  // Compass rose: course over ground, north up.
  w.g_rose = lv_scale_create(top);
  lv_obj_set_size(w.g_rose, 104, 104);
  lv_scale_set_mode(w.g_rose, LV_SCALE_MODE_ROUND_INNER);
  lv_scale_set_range(w.g_rose, 0, 345);
  lv_scale_set_angle_range(w.g_rose, 345);
  lv_scale_set_rotation(w.g_rose, 270);
  lv_scale_set_total_tick_count(w.g_rose, 24);
  lv_scale_set_major_tick_every(w.g_rose, 6);
  static const char* cardinal[] = {"N", "E", "S", "O", nullptr};
  lv_scale_set_text_src(w.g_rose, cardinal);
  lv_scale_set_label_show(w.g_rose, true);
  lv_obj_set_style_bg_opa(w.g_rose, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(w.g_rose, ui::color::surface, 0);
  lv_obj_set_style_radius(w.g_rose, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_arc_width(w.g_rose, 0, LV_PART_MAIN);
  lv_obj_set_style_line_color(w.g_rose, ui::color::text_faint, LV_PART_INDICATOR);
  lv_obj_set_style_length(w.g_rose, 6, LV_PART_INDICATOR);
  lv_obj_set_style_line_width(w.g_rose, 2, LV_PART_INDICATOR);
  lv_obj_set_style_line_color(w.g_rose, ui::color::line, LV_PART_ITEMS);
  lv_obj_set_style_length(w.g_rose, 3, LV_PART_ITEMS);
  lv_obj_set_style_line_width(w.g_rose, 1, LV_PART_ITEMS);
  lv_obj_set_style_text_font(w.g_rose, ui::font_small, LV_PART_INDICATOR);
  lv_obj_set_style_text_color(w.g_rose, ui::color::text_dim, LV_PART_INDICATOR);
  w.g_needle = lv_line_create(w.g_rose);
  lv_obj_add_flag(w.g_needle, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_pos(w.g_needle, 0, 0);
  lv_obj_set_size(w.g_needle, 104, 104);
  lv_obj_set_style_line_width(w.g_needle, 4, 0);
  lv_obj_set_style_line_color(w.g_needle, ui::color::accent, 0);
  lv_obj_set_style_line_rounded(w.g_needle, true, 0);
  lv_obj_t* mid = vstack(w.g_rose, 0);
  lv_obj_set_width(mid, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_center(mid);
  w.g_course = text(mid, "", ui::font_body, ui::color::text);
  w.g_course_dir = text(mid, "", ui::font_small, ui::color::text_dim);

  lv_obj_t* info = vstack(top, 1);
  lv_obj_set_flex_grow(info, 1);
  lv_obj_set_width(info, LV_SIZE_CONTENT);
  w.g_lat = text(info, "", ui::font_title, ui::color::text);
  w.g_lon = text(info, "", ui::font_title, ui::color::text);
  lv_obj_set_style_margin_bottom(w.g_lon, 3, 0);
  w.g_alt = kv(info, "Altitude", "");
  w.g_speed = kv(info, "Vitesse", "");
  w.g_sats = kv(info, "Satellites", "");
  w.g_time = kv(info, "Heure GPS", "");

  w.g_btn = ui::button(col, "", true, use_fix_cb, nullptr);
  lv_obj_set_width(w.g_btn, lv_pct(100));
  w.g_hint = lv_obj_get_child(w.g_btn, 0);
}

// The button says what it would do: announce the fix, or that it already is the advertised one.
static void gps_button(bool valid, bool same) {
  bool primary = valid && !same;
  lv_label_set_text(w.g_hint, !valid ? "En attente d'une position" : same ? "Position déjà annoncée" : "Annoncer cette position");
  lv_obj_set_style_bg_color(w.g_btn, primary ? ui::color::accent : ui::color::surface2, 0);
  // on the button, not its label: the focused style then wins and stays readable on the accent
  lv_obj_set_style_text_color(w.g_btn, primary ? ui::color::on_accent : ui::color::text_dim, 0);
  lv_obj_set_style_outline_color(w.g_btn, primary ? ui::color::text : ui::color::accent, LV_STATE_FOCUS_KEY);
}

// Course marker on the rim of the rose, pointing outwards.
static void gps_needle(float deg) {
  static lv_point_precise_t pts[2];
  float a = deg * (float)M_PI / 180.0f, sn = sinf(a), cs = cosf(a);
  const float c = 52, r1 = 24, r2 = 40;
  pts[0] = {c + r1 * sn, c - r1 * cs};
  pts[1] = {c + r2 * sn, c - r2 * cs};
  lv_line_set_points(w.g_needle, pts, 2);
}

static void refresh_gps() {
  if (!w.g_rose) {   // absent or switched off: rebuild if that changed
    if (gps::present() && gps::enabled()) go(P_GPS);
    return;
  }
  gps::Fix fx = gps::fix();
  char b[48], v[16], x[16];
  if (!fx.valid) {
    lv_label_set_text(w.g_lat, "Recherche…");
    lv_obj_set_style_text_color(w.g_lat, ui::color::text_dim, 0);
    lv_label_set_text(w.g_lon, "");
    int s = radio::gps_sats_in_view();
    lv_label_set_text(w.g_alt, "-");
    lv_label_set_text(w.g_speed, "-");
    if (s >= 0) snprintf(b, sizeof b, "%d en vue", s);
    lv_label_set_text(w.g_sats, s >= 0 ? b : "-");
    lv_label_set_text(w.g_time, "-");
    lv_label_set_text(w.g_course, "");
    lv_label_set_text(w.g_course_dir, "");
    lv_obj_add_flag(w.g_needle, LV_OBJ_FLAG_HIDDEN);
    gps_button(false, false);
    return;
  }
  lv_obj_set_style_text_color(w.g_lat, ui::color::text, 0);
  snprintf(b, sizeof b, "%s° %s", dec(v, sizeof v, fabs(fx.lat), 5), fx.lat >= 0 ? "N" : "S");
  lv_label_set_text(w.g_lat, b);
  snprintf(b, sizeof b, "%s° %s", dec(v, sizeof v, fabs(fx.lon), 5), fx.lon >= 0 ? "E" : "O");
  lv_label_set_text(w.g_lon, b);
  snprintf(b, sizeof b, "%s m", dec(v, sizeof v, fx.alt_m, 0));
  lv_label_set_text(w.g_alt, b);
  snprintf(b, sizeof b, "%s km/h", dec(v, sizeof v, fx.speed_kmh, fx.speed_kmh < 10 ? 1 : 0));
  lv_label_set_text(w.g_speed, b);
  snprintf(b, sizeof b, "%u · HDOP %s", fx.sats, dec(x, sizeof x, fx.hdop, 1));
  lv_label_set_text(w.g_sats, b);
  if (fx.epoch > 1700000000) fmt_clock(b, sizeof b, fx.epoch);
  lv_label_set_text(w.g_time, fx.epoch > 1700000000 ? b : "-");
  bool moving = fx.speed_kmh >= 2;   // below walking pace the course is noise
  if (moving) {
    snprintf(b, sizeof b, "%d°", (int)lroundf(fx.course_deg) % 360);
    lv_label_set_text(w.g_course, b);
    lv_label_set_text(w.g_course_dir, radio::compass_point(fx.course_deg));
    lv_obj_remove_flag(w.g_needle, LV_OBJ_FLAG_HIDDEN);
    gps_needle(fx.course_deg);
  } else {
    lv_label_set_text(w.g_course, "-");
    lv_label_set_text(w.g_course_dir, "à l'arrêt");
    lv_obj_add_flag(w.g_needle, LV_OBJ_FLAG_HIDDEN);
  }
  mesh_api::SelfInfo me = mesh_api::self();
  bool same = fabs(me.lat - fx.lat) < 1e-5 && fabs(me.lon - fx.lon) < 1e-5;
  gps_button(true, same);
}

// ============================ navigation ============================

static void refresh() {
  switch (g_page) {
    case P_HUB: refresh_hub(); break;
    case P_PACKETS: refresh_packets(); break;
    case P_SIGNAL: refresh_signal(); break;
    case P_LINK: refresh_link(); break;
    case P_GPS: refresh_gps(); break;
    case P_SCAN: case P_NEIGH: case P_DAY: survey::refresh(g_page); break;
    default: break;
  }
}

void radioui::go(Page p) {
  if (g_page == P_LINK && p != P_LINK && (g_lt.running || g_lt.login)) lt_stop();   // the test needs its screen
  g_page = p;
  memset(&w, 0, sizeof w);
  survey::leave();
  lv_group_remove_all_objs(ui::group());   // else deleting the focused one walks the focus through the rest
  lv_obj_clean(g_root);
  switch (p) {
    case P_HUB: build_hub(); break;
    case P_PACKETS: build_packets(); break;
    case P_FILTER: build_filter(); break;
    case P_DETAIL: build_detail(); break;
    case P_SIGNAL: build_signal(); break;
    case P_PICK: build_pick(); break;
    case P_LINK: build_link(); break;
    case P_GPS: build_gps(); break;
    default: survey::build(p, g_root); break;
  }
  refresh();
}

static void tick_cb(lv_timer_t*) {
  static uint32_t last_full;
  uint32_t now = radio::clock_ms();
  bool second = now - last_full >= 1000;
  if (second) last_full = now;
  // Every second for clocks and ages; sooner when the data under the page changed.
  if (second || (g_page == P_PACKETS && g_log_dirty) || (g_page == P_LINK && g_lt_dirty)) refresh();
}

static void create(lv_obj_t* root) {
  g_root = root;
  if (!g_st) {
    g_page = g_entry = P_HUB;
    ui::header(root, "Radio");
    ui::empty_state(ui::column(root), LV_SYMBOL_WARNING, "Mémoire insuffisante",
                    "Les outils radio n'ont pas pu démarrer. Redémarrez l'appareil.");
    return;
  }
  const char* arg = ui::open_arg();
  static const struct { const char* arg; Page page; } args[] = {
      {"packets", P_PACKETS}, {"signal", P_SIGNAL}, {"link", P_PICK}, {"gps", P_GPS},
      {"scan", P_SCAN}, {"neighbours", P_NEIGH}, {"day", P_DAY}, {"report", P_REPORT}};
  Page p = P_HUB;
  for (auto& a : args) if (!strcmp(arg, a.arg)) p = a.page;
  g_entry = p;
  g_page = P_HUB;
  go(p);
  g_timer = lv_timer_create(tick_cb, 250, nullptr);
}

static void destroy() {
  if (g_lt.running || g_lt.login) lt_stop();
  survey::leave();
  if (g_timer) lv_timer_delete(g_timer);
  g_timer = nullptr;
  g_root = nullptr;
  memset(&w, 0, sizeof w);
}

static bool on_back() {
  if (g_page == g_entry) return false;
  switch (g_page) {
    case P_FILTER: case P_DETAIL: go(P_PACKETS); break;
    case P_LINK: go(P_PICK); break;
    case P_NEIGH_ONE: go(P_NEIGH); break;
    case P_QR: go(P_REPORT); break;
    default: go(P_HUB); break;
  }
  return true;
}

static void boot() {
  g_st = new (std::nothrow) Store();
  survey::boot();
  mesh_api::subscribe(on_mesh, nullptr);
}

static void bg_loop() {
  radio::demo_tick();   // before sampling: the simulator seeds its history with past clock values
  // Sample tx airtime every pass so sends land in the minute they happened, even with no rx.
  if (g_st) g_st->hist.tx_total(radio::clock_ms(), radio::tx_airtime_total_ms());
  lt_tick();
  survey::bg();
}

App app_radio = {"radio", "Radio", LV_SYMBOL_AUDIO, 0, create, destroy, on_back, boot, bg_loop, false};
