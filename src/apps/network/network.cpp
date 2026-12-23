// Réseau: the bemeshlink.app companion. National/area health, alerts, "Suis-je entendu ?",
// nearby repeaters and the predicted reach at my position; the other views are in pages.cpp.
// Offline-first: the last good answers are cached on SPIFFS (/net_*.bin, the repeater directory is the
// big one: about 50 KB) and refreshed on open and every 15 min in the background.
#include "ui/ui.h"
#include "core/power.h"
#include "core/gps.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/sys.h"
#include "netdata.h"
#include "internal.h"
#include "shared.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace netdata;
using namespace netapp;

// ---------------------------------------------------------------- data + cache

struct Model { Overview ov; Nearby near; Heard heard; Reach reach; };
static Model* M;   // ~7 KB, malloc'd at boot so it lands outside internal RAM when it can
static Directory* g_dir;   // ~48 KB, PSRAM: every repeater of the region, filled by the nearby pages
static const char* const DIR_FILE = "/net_dir.bin";

enum Dataset { D_OV, D_NEAR, D_HEARD, D_REACH, D_COUNT };
struct Job {
  bool busy;
  uint32_t attempt_ms;   // last request started (sys::millis), 0 = never
  uint32_t ok_ms;        // last success in this boot, 0 = none
  int err;               // 0 or the status of the last failure
};
static Job J[D_COUNT];
static const char* const FILES[D_COUNT] = {"/net_ov.bin", "/net_near.bin", "/net_heard.bin", "/net_reach.bin"};
static const uint32_t MAGIC = 0x4E4C4D42;   // "BMLN"

static void* data_of(int d) {
  return d == D_OV ? (void*)&M->ov : d == D_NEAR ? (void*)&M->near : d == D_HEARD ? (void*)&M->heard : (void*)&M->reach;
}
static uint32_t size_of(int d) {
  return d == D_OV ? sizeof(Overview) : d == D_NEAR ? sizeof(Nearby) : d == D_HEARD ? sizeof(Heard) : sizeof(Reach);
}
static uint32_t fetched_of(int d) { return *(uint32_t*)data_of(d); }   // every struct starts with fetched

void netapp::save_blob(const char* file, const void* data, uint32_t n) {
  uint8_t* buf = (uint8_t*)malloc(n + 8);
  if (!buf) return;
  uint32_t hdr[2] = {MAGIC, n};
  memcpy(buf, hdr, 8);
  memcpy(buf + 8, data, n);
  sys::file_write(file, buf, n + 8);
  free(buf);
}

// False (data untouched) when missing or when the struct's size changed: start fresh.
bool netapp::load_blob(const char* file, void* data, uint32_t n) {
  uint32_t len = 0, hdr[2];
  uint8_t* buf = (uint8_t*)malloc(n + 8);
  if (!buf) return false;
  bool ok = sys::file_read(file, buf, n + 8, len) && len == n + 8;
  if (ok) {
    memcpy(hdr, buf, 8);
    ok = hdr[0] == MAGIC && hdr[1] == n;
    if (ok) memcpy(data, buf + 8, n);
  }
  free(buf);
  return ok;
}

static void save(int d) { save_blob(FILES[d], data_of(d), size_of(d)); }

static void load(int d) {
  load_blob(FILES[d], data_of(d), size_of(d));
  // a damaged file must not index past the arrays
  if (M->ov.nproblems > MAX_PROBLEMS) M->ov.nproblems = 0;
  if (M->ov.nspark > SPARK) M->ov.nspark = 0;
  if (M->ov.narea > SPARK) M->ov.narea = 0;
  if (M->ov.npkts > 24) M->ov.npkts = 0;
  if (M->near.n > NEAR_MAX) M->near.n = 0;
  if (M->heard.nobs > HEARD_OBS) M->heard.nobs = 0;
  if (M->heard.nrelays > HEARD_RELAYS) M->heard.nrelays = 0;
  if (M->reach.nbest > 3) M->reach.nbest = 0;
}

const netdata::Directory& netapp::directory() {
  static const Directory none = {};
  return g_dir ? *g_dir : none;
}

const DirEntry* network_data::lookup(uint32_t id) { return dir_find(netapp::directory(), id); }
const char* network_data::home_area() { return M ? netdata::home_area(M->near) : ""; }

bool netapp::clock_ok() { return mesh_api::now() > 1700000000u; }
static uint32_t stamp() { return clock_ok() ? mesh_api::now() : 1; }   // 1 = fetched, time unknown

// Seconds since the data was fetched, -1 if unknown.
static long age_s(int d) {
  uint32_t f = fetched_of(d);
  if (f > 1700000000u && clock_ok() && mesh_api::now() >= f) return mesh_api::now() - f;
  if (J[d].ok_ms) return (sys::millis() - J[d].ok_ms) / 1000;
  return -1;
}

bool netapp::position(float& lat, float& lon) {
  gps::Fix f = gps::fix();
  if (gps::enabled() && f.valid) { lat = (float)f.lat; lon = (float)f.lon; return true; }
  mesh_api::SelfInfo s = mesh_api::self();
  if (s.lat != 0 || s.lon != 0) { lat = (float)s.lat; lon = (float)s.lon; return true; }
  return false;
}

// ---------------------------------------------------------------- screen state

static View g_view = V_OVERVIEW;
static View g_resume = V_OVERVIEW;   // view to show when we come back from another app
static bool g_direct;                // opened on one repeater by another app: back from it returns there
static lv_obj_t* g_root;        // non-null while our screen is shown
static lv_obj_t* g_fresh;       // header label with the data age
static lv_timer_t* g_timer;
static struct { View view; int focus; } g_stack[6];   // where back goes, and the row it came from
static int g_depth;
static bool g_ov_stale;        // my area changed: the score must be fetched again
View netapp::view() { return g_view; }
bool netapp::shown() { return g_root != nullptr; }
void netapp::update_badge() { ui::set_badge("network", (M ? critical_unacked(M->ov) : 0) + watched_down()); }
static void tick(bool opening);

static void changed(int d) {
  if (!g_root) return;
  static const View owner[D_COUNT] = {V_OVERVIEW, V_NEAR, V_HEARD, V_REACH};
  // the province view and Merle's neighbours read the directory that the nearby pages fill
  if (g_view == V_OVERVIEW || g_view == owner[d] || (d == D_OV && g_view == V_ALERTS) || (d == D_NEAR && g_view >= V_PROV)) render();
}

// ---------------------------------------------------------------- fetching

void netapp::url(char* out, size_t n, const char* path) { snprintf(out, n, "%s/api/v1/%s", net::api_base(), path); }
static void finish(int d, int err) {
  J[d].busy = false;
  J[d].err = err;
  if (!err) { J[d].ok_ms = sys::millis() | 1; *(uint32_t*)data_of(d) = stamp(); save(d); }
  changed(d);
}

static void announce_alerts() {
  int i = take_new_critical(M->ov);
  if (i >= 0 && !(g_root && g_view == V_ALERTS)) {   // g_view outlives the screen
    char t[160];
    snprintf(t, sizeof t, "Alerte réseau : %s", M->ov.problems[i].title);
    ui::toast(t, ui::Toast::Error);
  }
  if (g_root && g_view == V_ALERTS) ack_all(M->ov);
  update_badge();
}

// Overview: summary -> score -> traffic -> observers, one after the other.
static const char* const OV_STEPS[] = {"summary", "score", "traffic", "observers?region=true&limit=1"};
static bool g_ov_open;   // the refresh in flight was asked for by a user looking at it
static void ov_step(int step);
static void on_ov(const net::Response& r, void* ctx) {
  int step = (int)(intptr_t)ctx;
  const char* b = r.body.data();
  size_t n = r.body.size();
  bool ok = r.status == 200;
  if (ok) {
    if (step == 0) ok = parse_summary(b, n, M->ov);
    else if (step == 1 && (ok = parse_score(b, n, home_area(M->near), M->ov))) M->ov.score_fetched = stamp();
    else if (step == 2) ok = parse_traffic(b, n, M->ov);
    else { long t = parse_total(b, n); if (t >= 0) M->ov.observers = (int16_t)t; }
  }
  if (r.status == 200 && !ok) printf("network: %s unreadable (%u bytes)\n", OV_STEPS[step], (unsigned)n);
  if (step == 0) {
    if (!ok) { finish(D_OV, r.status == 200 ? -10 : r.status ? r.status : -1); return; }
    announce_alerts();
  }
  if (step + 1 < 4) ov_step(step + 1);
  else finish(D_OV, 0);   // the summary is what matters; a missing extra keeps its last value
}
static void ov_step(int step) {
  // /score is 130 KB of history moving every 30 min: keep ours while it is recent enough
  if (step == 1 && !score_due(M->ov, home_area(M->near), mesh_api::now(), g_ov_open ? 30 * 60 : 60 * 60)) step = 2;
  char u[128];
  url(u, sizeof u, OV_STEPS[step]);
  net::request("GET", u, "", nullptr, on_ov, (void*)(intptr_t)step);
}

// Nearby: pages of the region's repeaters, merged into the nearest 20 around my position.
static Nearby* g_near_scratch;
static Directory* g_dir_scratch;
static long g_near_offset;   // offset of the page in flight
static void near_page(long offset);
static void on_near(const net::Response& r, void*) {
  long next = r.status == 200 ? parse_nodes_page(r.body.data(), r.body.size(), g_near_scratch->lat, g_near_scratch->lon, *g_near_scratch, g_dir_scratch) : -2;
  if (next > g_near_offset && next < 5000) { near_page(next); return; }   // must advance, or a bad answer loops forever
  if (next >= 0) next = -2;
  if (next == -1) {
    M->near = *g_near_scratch;
    // repeaters rarely change: not 50 KB of flash (and a stalled UI) on every refresh
    if (g_dir && g_dir_scratch && g_dir_scratch->n &&
        memcmp(g_dir, g_dir_scratch, offsetof(Directory, e) + g_dir_scratch->n * sizeof(DirEntry))) {
      *g_dir = *g_dir_scratch;
      save_blob(DIR_FILE, g_dir, offsetof(Directory, e) + g_dir->n * sizeof(DirEntry));
    }
  }
  free(g_dir_scratch);
  g_dir_scratch = nullptr;
  free(g_near_scratch);
  g_near_scratch = nullptr;
  bool area_changed = next == -1 && strcmp(home_area(M->near), M->ov.area) != 0;
  finish(D_NEAR, next == -1 ? 0 : r.status == 200 ? -10 : r.status ? r.status : -1);
  if (area_changed) g_ov_stale = true;
  tick(false);
}
static void near_page(long offset) {
  g_near_offset = offset;
  char path[64], u[128];
  snprintf(path, sizeof path, "nodes?region=true&limit=200&offset=%ld", offset);
  url(u, sizeof u, path);
  net::request("GET", u, "", nullptr, on_near, nullptr);
}

static void on_heard(const net::Response& r, void*) {
  bool ok = r.status == 200 && parse_heard(r.body.data(), r.body.size(), M->heard);
  finish(D_HEARD, ok ? 0 : r.status == 200 ? -10 : r.status ? r.status : -1);
}

static void on_reach(const net::Response& r, void* ctx) {
  float* at = (float*)ctx;
  // 400 = outside the computed zone, 404 = no coverage map: both are answers worth keeping
  bool ok = r.status == 200 ? parse_reach(r.body.data(), r.body.size(), M->reach) : r.status == 400 || r.status == 404;
  if (ok) { M->reach.status = (int16_t)r.status; M->reach.lat = at[0]; M->reach.lon = at[1]; if (r.status != 200) M->reach.nbest = 0; }
  finish(D_REACH, ok ? 0 : r.status == 200 ? -10 : r.status ? r.status : -1);
}

static void start(int d) {
  J[d].busy = true;
  J[d].attempt_ms = sys::millis() | 1;
  char u[160];
  float lat, lon;
  if (d == D_OV) {
    g_ov_stale = false;
    ov_step(0);
  } else if (d == D_HEARD) {
    char path[96];
    mesh_api::SelfInfo s = mesh_api::self();
    int o = snprintf(path, sizeof path, "heard?node=");
    for (int i = 0; i < 32; i++) o += snprintf(path + o, sizeof path - o, "%02x", s.pub_key[i]);
    url(u, sizeof u, path);
    net::request("GET", u, "", nullptr, on_heard, nullptr);
  } else if (position(lat, lon)) {
    if (d == D_NEAR) {
      g_near_scratch = (Nearby*)calloc(1, sizeof(Nearby));
      if (!g_near_scratch) { J[d].busy = false; return; }
      g_near_scratch->lat = lat;
      g_near_scratch->lon = lon;
      g_dir_scratch = (Directory*)calloc(1, sizeof(Directory));
      near_page(0);
    } else {
      static float at[2];
      at[0] = lat; at[1] = lon;
      char path[64];
      snprintf(path, sizeof path, "reach?lat=%.4f&lon=%.4f", lat, lon);
      url(u, sizeof u, path);
      net::request("GET", u, "", nullptr, on_reach, at);
    }
  } else {
    J[d].busy = false;
  }
}

void netapp::load_directory() {
  if (!directory().n && !J[D_NEAR].busy && net::state() == net::State::Online) start(D_NEAR);
}

static bool can(int d, uint32_t retry_ms) {
  return !J[d].busy && (!J[d].attempt_ms || sys::millis() - J[d].attempt_ms >= retry_ms);
}
static bool due(int d, long max_age_s, uint32_t retry_ms) {
  if (!can(d, retry_ms)) return false;
  long a = age_s(d);
  return !fetched_of(d) || a < 0 || a >= max_age_s;
}

// Starts whatever is stale. opening: the user is looking, so be quicker than in the background.
static void tick(bool opening) {
  if (!M || net::state() != net::State::Online) return;
  uint32_t retry = opening ? 30000 : 15 * 60000;
  long fresh = opening ? 120 : 15 * 60;
  float lat, lon;
  bool pos = position(lat, lon);
  bool near_moved = pos && M->near.fetched && distance_km(lat, lon, M->near.lat, M->near.lon) > 3.0f;
  bool reach_moved = pos && M->reach.fetched && distance_km(lat, lon, M->reach.lat, M->reach.lon) > 0.3f;
  // moving: the nearby list is ~750 KB of pages, so at most every 10 min; reach is one small request
  if (pos && (due(D_NEAR, 6 * 3600, retry) || (near_moved && can(D_NEAR, 10 * 60000)))) start(D_NEAR);
  g_ov_open = opening;
  if (due(D_OV, fresh, retry) || (g_ov_stale && can(D_OV, 30000))) start(D_OV);
  if (due(D_HEARD, fresh, retry)) start(D_HEARD);
  if (pos && (due(D_REACH, 6 * 3600, retry) || (reach_moved && can(D_REACH, 60000)))) start(D_REACH);
}

// ---------------------------------------------------------------- small UI pieces (ui:: tokens only)

lv_obj_t* netapp::text(lv_obj_t* parent, const char* s, const lv_font_t* font, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

lv_obj_t* netapp::wrap(lv_obj_t* parent, const char* s, const lv_font_t* font, lv_color_t c) {
  lv_obj_t* l = text(parent, s, font, c);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  return l;
}

lv_obj_t* netapp::plain(lv_obj_t* parent, lv_flex_flow_t flow) {
  lv_obj_t* b = lv_obj_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(b, flow);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
  return b;
}

static lv_color_t level_color(uint8_t l) {
  return l == LEVEL_OK ? ui::color::ok : l == LEVEL_WARN ? ui::color::warn : l == LEVEL_BAD ? ui::color::danger : ui::color::text_faint;
}
lv_color_t netapp::status_color(uint8_t s) {
  return s == ST_UP ? ui::color::ok : s == ST_UNCERTAIN ? ui::color::warn
       : (s == ST_DOWN || s == ST_LIKELY_DOWN) ? ui::color::danger : ui::color::text_faint;
}

// Pill: a short state in its colour on a tinted background.
lv_obj_t* netapp::pill(lv_obj_t* parent, const char* s, lv_color_t c) {
  lv_obj_t* l = text(parent, s, ui::font_small, c);
  lv_obj_set_style_bg_opa(l, LV_OPA_20, 0);
  lv_obj_set_style_bg_color(l, c, 0);
  lv_obj_set_style_radius(l, 9, 0);
  lv_obj_set_style_pad_hor(l, 8, 0);
  lv_obj_set_style_pad_ver(l, 2, 0);
  return l;
}

// Sparkline of v[0..n) (oldest first) in a w x h box.
static lv_obj_t* spark(lv_obj_t* parent, const float* v, int n, int w, int h, lv_color_t c) {
  lv_obj_t* ch = lv_chart_create(parent);
  lv_obj_remove_style_all(ch);
  lv_obj_set_size(ch, w, h);
  lv_chart_set_type(ch, LV_CHART_TYPE_LINE);
  lv_chart_set_div_line_count(ch, 0, 0);
  lv_chart_set_point_count(ch, n);
  lv_obj_set_style_line_width(ch, 2, LV_PART_ITEMS);
  lv_obj_set_style_line_rounded(ch, true, LV_PART_ITEMS);
  lv_obj_set_style_width(ch, 0, LV_PART_INDICATOR);
  lv_obj_set_style_height(ch, 0, LV_PART_INDICATOR);
  lv_obj_remove_flag(ch, LV_OBJ_FLAG_CLICKABLE);
  float lo = 1e9f, hi = -1e9f;
  for (int i = 0; i < n; i++) { lo = fminf(lo, v[i]); hi = fmaxf(hi, v[i]); }
  float pad = fmaxf((hi - lo) * 0.15f, 1.0f);   // a flat series stays a calm line in the middle
  lv_chart_set_range(ch, LV_CHART_AXIS_PRIMARY_Y, (int32_t)((lo - pad) * 10), (int32_t)((hi + pad) * 10));
  lv_chart_series_t* s = lv_chart_add_series(ch, c, LV_CHART_AXIS_PRIMARY_Y);
  for (int i = 0; i < n; i++) lv_chart_set_value_by_id(ch, s, i, (int32_t)(v[i] * 10));
  return ch;
}

static lv_obj_t* meter(lv_obj_t* parent, float p, lv_color_t c) {
  lv_obj_t* b = lv_bar_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_height(b, 6);
  lv_obj_set_flex_grow(b, 1);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface2, 0);
  lv_obj_set_style_radius(b, 3, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(b, c, LV_PART_INDICATOR);
  lv_obj_set_style_radius(b, 3, LV_PART_INDICATOR);
  lv_bar_set_range(b, 0, 1000);
  lv_bar_set_value(b, (int32_t)(fminf(fmaxf(p, 0), 1) * 1000), LV_ANIM_OFF);
  return b;
}

// Reading card: focusable so the trackball can scroll through long text, no action.
lv_obj_t* netapp::reading_card(lv_obj_t* parent) {
  lv_obj_t* c = ui::card(parent);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(c, 2, 0);
  lv_obj_set_style_outline_width(c, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(c, ui::color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_bg_color(c, ui::color::surface2, LV_STATE_FOCUSED);
  lv_group_add_obj(ui::group(), c);
  return c;
}

void netapp::row_icon_color(lv_obj_t* row, lv_color_t c) { lv_obj_set_style_text_color(lv_obj_get_child(row, 0), c, 0); }

// Turns a ui::row's icon into a status dot (same 18 px slot so rows stay aligned).
void netapp::row_dot(lv_obj_t* row, lv_color_t c) {
  lv_obj_t* i = lv_obj_get_child(row, 0);
  lv_label_set_text(i, "");
  lv_obj_set_size(i, 8, 8);
  lv_obj_set_style_margin_hor(i, 5, 0);
  lv_obj_set_style_radius(i, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(i, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(i, c, 0);
}

// ui::row's title and detail truncate only with a fixed height: pin them to one line each.
lv_obj_t* netapp::oneline(lv_obj_t* row) {
  lv_obj_t* mid = lv_obj_get_child(row, 1);
  for (uint32_t i = 0; i < lv_obj_get_child_count(mid); i++) {
    lv_obj_t* l = lv_obj_get_child(mid, i);
    lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
  }
  return row;
}

static void pct(char* out, size_t n, float p) { snprintf(out, n, "%d %%", (int)lroundf(fminf(fmaxf(p, 0), 1) * 100)); }

// ---------------------------------------------------------------- shared states

static void fresh_text(char* out, size_t n, int d) {
  out[0] = 0;
  long a = age_s(d);
  if (J[d].busy && !fetched_of(d)) snprintf(out, n, "Chargement…");
  else if (a >= 0 && net::state() == net::State::Online && !J[d].err) fmt_ago(out, n, a);
}

static int view_dataset() {
  return g_view == V_NEAR ? D_NEAR : g_view == V_HEARD ? D_HEARD : g_view == V_REACH ? D_REACH : D_OV;
}

static void update_fresh(lv_timer_t*) {
  if (!g_fresh || g_view > V_REACH) return;
  char s[48];
  fresh_text(s, sizeof s, view_dataset());
  lv_label_set_text(g_fresh, s);
}

// Thin strip under the header when what we show may be old.
static void stale_banner(lv_obj_t* root, int d) {
  if (!fetched_of(d)) return;
  bool offline = net::state() != net::State::Online;
  if (!offline && !J[d].err) return;
  char ago[32] = "", s[96];
  long a = age_s(d);
  if (a >= 0) fmt_ago(ago, sizeof ago, a);
  snprintf(s, sizeof s, "%s%s%s", offline ? "Hors ligne" : "Serveur injoignable", ago[0] ? " · mis à jour " : "", ago);
  lv_obj_t* b = plain(root, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface, 0);
  lv_obj_set_style_pad_hor(b, 10, 0);
  lv_obj_set_style_pad_ver(b, 4, 0);
  lv_obj_set_style_pad_column(b, 6, 0);
  text(b, offline ? LV_SYMBOL_WIFI : LV_SYMBOL_WARNING, ui::font_small, ui::color::warn);
  text(b, s, ui::font_small, ui::color::text_dim);
}

static void retry_cb(lv_event_t*) {
  int d = view_dataset();
  J[d].attempt_ms = 0;
  if (net::state() == net::State::Online) start(d);
  render();
}
void netapp::leave_to(const char* app, const char* arg) {
  g_resume = g_view;
  ui::open(app, arg);
}
static void wifi_cb(lv_event_t*) { leave_to("settings", ""); }

// When there is nothing cached for d: loading, offline or error. Returns true if it drew one.
static bool no_data(lv_obj_t* col, int d) {
  if (fetched_of(d)) return false;
  bool online = net::state() == net::State::Online;
  lv_obj_t* box;
  if (online && (J[d].busy || !J[d].attempt_ms)) {
    ui::empty_state(col, LV_SYMBOL_REFRESH, "Chargement…", "Un instant, bemeshlink.app répond.");
    return true;
  }
  if (!online) {
    box = ui::empty_state(col, LV_SYMBOL_WIFI, "Pas encore de données", "Connectez le Wi-Fi pour voir le réseau depuis bemeshlink.app.");
    lv_obj_set_style_pad_row(box, 6, 0);
    ui::focus(ui::button(box, "Réglages Wi-Fi", true, wifi_cb, nullptr));
  } else {
    box = ui::empty_state(col, LV_SYMBOL_WARNING, "Serveur injoignable", "bemeshlink.app ne répond pas pour le moment.");
    lv_obj_set_style_pad_row(box, 6, 0);
    ui::focus(ui::button(box, "Réessayer", true, retry_cb, nullptr));
  }
  return true;
}

// ---------------------------------------------------------------- views

static void go_watch(lv_event_t*) { open_view(V_WATCH); }
static void go_prov(lv_event_t*) { open_prov(); }
static void go_prefix(lv_event_t*) { open_prefix(); }
static void go_alerts(lv_event_t*) { open_view(V_ALERTS); }
static void go_heard(lv_event_t*) { open_view(V_HEARD); }
static void go_near(lv_event_t*) { open_view(V_NEAR); }
static void go_reach(lv_event_t*) { open_view(V_REACH); }

static void build_overview(lv_obj_t* col) {
  const Overview& o = M->ov;
  if (no_data(col, D_OV)) return;
  char s[96], v[32];

  // Hero: the health score of my area (or the country), its trend and the network's state.
  bool area = o.area[0] && !isnan(o.area_score);
  float score = area ? o.area_score : o.score, before = area ? o.area_24h : o.score_24h;
  // focusable and first, so the screen opens at the top; Enter explains the state with the alerts
  lv_obj_t* hero = reading_card(col);
  lv_obj_set_layout(hero, LV_LAYOUT_NONE);   // children are placed by hand below
  lv_obj_add_flag(hero, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(hero, go_alerts, LV_EVENT_CLICKED, nullptr);
  lv_obj_set_height(hero, 80);
  lv_obj_set_style_pad_hor(hero, 10, 0);
  lv_obj_set_style_pad_ver(hero, 8, 0);
  lv_obj_t* where = plain(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(where, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_column(where, 6, 0);
  text(where, area ? area_name(o.area) : "Belgique", ui::font_small, ui::color::text_dim);
  if (area && !isnan(o.score)) { snprintf(s, sizeof s, "Belgique %d", (int)lroundf(o.score)); text(where, s, ui::font_small, ui::color::text_faint); }
  lv_obj_t* big = plain(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(big, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(big, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(big, 4, 0);
  lv_obj_align(big, LV_ALIGN_TOP_LEFT, 0, 13);
  snprintf(s, sizeof s, "%d", isnan(score) ? 0 : (int)lroundf(score));
  text(big, isnan(score) ? "–" : s, ui::font_display, ui::color::text);
  lv_obj_t* of = text(big, "/ 100", ui::font_small, ui::color::text_faint);
  lv_obj_set_style_pad_bottom(of, 5, 0);
  // trend over 24 h
  lv_color_t tc = ui::color::text_faint;
  if (!isnan(score) && !isnan(before)) {
    float dlt = score - before;
    if (fabsf(dlt) < 0.5f) snprintf(s, sizeof s, "Stable sur 24 h");
    else { fmt_dec(v, sizeof v, fabsf(dlt), 1); snprintf(s, sizeof s, "%s%s sur 24 h", dlt > 0 ? "+" : "−", v); tc = dlt > 0 ? ui::color::ok : ui::color::danger; }
  } else {
    snprintf(s, sizeof s, "Score de santé");
  }
  lv_obj_t* trend = text(hero, s, ui::font_small, tc);
  lv_obj_align(trend, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t* lvl = pill(hero, level_fr(o.level), level_color(o.level));
  lv_obj_align(lvl, LV_ALIGN_TOP_RIGHT, 0, -2);
  const float* sp = area ? o.area_spark : o.spark;
  int nsp = area ? o.narea : o.nspark;
  if (nsp >= 2) lv_obj_align(spark(hero, sp, nsp, 120, 34, ui::color::accent), LV_ALIGN_BOTTOM_RIGHT, 0, 0);

  // Key numbers, quieter than the score.
  lv_obj_t* strip = ui::card(col);
  lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_all(strip, 0, 0);
  struct { const char* value; const char* caption; } cells[3];
  char a[16], b[16], c[16];
  // the site counts followed repeaters (those an outage would show for): say the same numbers
  bool followed = o.followed > 0 && o.followed_up >= 0;
  if (followed) snprintf(a, sizeof a, "%d / %d", o.followed_up, o.followed);
  else if (o.up >= 0) fmt_int(a, sizeof a, o.up); else snprintf(a, sizeof a, "–");
  if (o.observers > 0) fmt_int(b, sizeof b, o.observers); else snprintf(b, sizeof b, "–");
  if (!isnan(o.pkts_h)) fmt_int(c, sizeof c, lroundf(o.pkts_h)); else snprintf(c, sizeof c, "–");
  cells[0] = {a, followed ? "suivis en service" : "répéteurs actifs"};
  cells[1] = {b, "observateurs"};
  cells[2] = {c, "paquets/h"};
  for (int i = 0; i < 3; i++) {
    lv_obj_t* cell = plain(strip, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(cell, 0);
    lv_obj_set_flex_grow(cell, i ? 3 : 4);   // the first caption is the longest
    lv_obj_set_style_pad_hor(cell, 10, 0);
    lv_obj_set_style_pad_ver(cell, 5, 0);
    if (i) {
      lv_obj_set_style_border_side(cell, LV_BORDER_SIDE_LEFT, 0);
      lv_obj_set_style_border_width(cell, 1, 0);
      lv_obj_set_style_border_color(cell, ui::color::line, 0);
    }
    text(cell, cells[i].value, ui::font_body, ui::color::text);
    text(cell, cells[i].caption, ui::font_small, ui::color::text_dim);
  }

  // Doors to the detail screens, each with its latest answer as the detail line.
  int crit = 0, warn = 0;
  for (int i = 0; i < o.nproblems; i++) (o.problems[i].severity == SEV_CRITICAL ? crit : warn)++;
  if (!o.nproblems) snprintf(s, sizeof s, "Aucun problème signalé");
  else if (crit && warn) snprintf(s, sizeof s, "%d critique%s · %d à surveiller", crit, crit > 1 ? "s" : "", warn);
  else if (crit) snprintf(s, sizeof s, "%d critique%s", crit, crit > 1 ? "s" : "");
  else snprintf(s, sizeof s, "%d à surveiller", warn);
  snprintf(v, sizeof v, "%d", o.nproblems);
  lv_obj_t* r = oneline(ui::row(col, LV_SYMBOL_BELL, "Alertes", s, o.nproblems ? v : nullptr, go_alerts, nullptr));
  row_icon_color(r, crit ? ui::color::danger : warn ? ui::color::warn : ui::color::ok);

  const Heard& h = M->heard;
  long ago = h.last && clock_ok() && mesh_api::now() >= h.last ? (long)(mesh_api::now() - h.last) : -1;
  if (!h.fetched) snprintf(s, sizeof s, "Pas encore vérifié");
  else if (!h.receptions) snprintf(s, sizeof s, "Pas entendu ces 7 derniers jours");
  else {
    char when[32] = "récemment";
    if (ago >= 0) fmt_ago(when, sizeof when, ago);
    snprintf(s, sizeof s, "Oui, %s · %d observateur%s", when, h.observers, h.observers > 1 ? "s" : "");
  }
  r = oneline(ui::row(col, LV_SYMBOL_VOLUME_MAX, "Suis-je entendu ?", s, nullptr, go_heard, nullptr));
  row_icon_color(r, !h.fetched ? ui::color::text_faint : h.receptions ? ui::color::ok : ui::color::warn);

  float lat, lon;
  bool pos = position(lat, lon);
  if (M->near.n) {
    char km[16];
    fmt_km(km, sizeof km, M->near.r[0].km);
    snprintf(s, sizeof s, "%s à %s", M->near.r[0].name, km);
  } else {
    snprintf(s, sizeof s, pos ? "Pas encore chargé" : "Position inconnue");
  }
  oneline(ui::row(col, LV_SYMBOL_GPS, "Répéteurs proches", s, nullptr, go_near, nullptr));

  const Reach& re = M->reach;
  if (!re.fetched) snprintf(s, sizeof s, pos ? "Pas encore estimée" : "Position inconnue");
  else if (re.status == 400) snprintf(s, sizeof s, "Hors de la zone calculée");
  else if (re.status != 200) snprintf(s, sizeof s, "Estimation indisponible");
  else { char p1[8], p2[8]; pct(p1, sizeof p1, re.street); pct(p2, sizeof p2, re.window); snprintf(s, sizeof s, "Rue %s · fenêtre %s", p1, p2); }
  oneline(ui::row(col, LV_SYMBOL_WIFI, "Portée ici", s, nullptr, go_reach, nullptr));

  watch_summary(s, sizeof s);
  r = oneline(ui::row(col, ui::icon::STAR, "Mes répéteurs", s, nullptr, go_watch, nullptr));
  if (watched_down()) row_icon_color(r, ui::color::danger);
  const char* code = netdata::home_area(M->near);
  snprintf(s, sizeof s, "Pannes et goulets%s%s", code[0] ? " · " : "", code[0] ? area_name(code) : "");
  oneline(ui::row(col, LV_SYMBOL_WARNING, "Ma province", s, nullptr, go_prov, nullptr));
  oneline(ui::row(col, ui::icon::HASH, "Préfixe libre", "Pour installer un nouveau répéteur", nullptr, go_prefix, nullptr));
}

static void build_alerts(lv_obj_t* col) {
  const Overview& o = M->ov;
  if (no_data(col, D_OV)) return;
  if (!o.nproblems) {
    lv_obj_t* e = ui::empty_state(col, LV_SYMBOL_OK, "Aucune alerte", "Le réseau ne signale aucun problème pour l’instant.");
    lv_obj_set_style_text_color(lv_obj_get_child(e, 0), ui::color::ok, 0);
    return;
  }
  for (int i = 0; i < o.nproblems; i++) {
    const Problem& p = o.problems[i];
    lv_color_t c = p.severity == SEV_CRITICAL ? ui::color::danger : p.severity == SEV_WARNING ? ui::color::warn : ui::color::info;
    lv_obj_t* card = reading_card(col);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(card, 3, 0);
    lv_obj_set_style_border_color(card, c, 0);
    lv_obj_set_style_pad_left(card, 10, 0);
    text(card, p.severity == SEV_CRITICAL ? "CRITIQUE" : p.severity == SEV_WARNING ? "À SURVEILLER" : "INFO", ui::font_small, c);
    wrap(card, p.title, ui::font_body, ui::color::text);
    lv_obj_t* act = wrap(card, p.action, ui::font_small, ui::color::text_dim);
    lv_obj_set_style_pad_top(act, 2, 0);
  }
}

static void advert_cb(lv_event_t*) {
  mesh_api::send_advert(true);
  ui::toast("Annonce envoyée. Revenez dans quelques minutes.", ui::Toast::Ok);
}

// The report as a channel message or a QR code. No position and no relay name: a channel is public.
static void share_cb(lv_event_t*) {
  static char msg[200];
  if (g_view == V_HEARD) {
    snprintf(msg, sizeof msg, "Suis-je entendu ? %d annonce%s captée%s par %d observateur%s en 7 j (bemeshlink.app)",
             M->heard.adverts, M->heard.adverts > 1 ? "s" : "", M->heard.adverts > 1 ? "s" : "",
             M->heard.observers, M->heard.observers > 1 ? "s" : "");
  } else {
    snprintf(msg, sizeof msg, "Portée ici : rue %d %%, fenêtre %d %%, toit %d %% (estimation bemeshlink.app)",
             (int)lroundf(M->reach.street * 100), (int)lroundf(M->reach.window * 100), (int)lroundf(M->reach.roof * 100));
  }
  share(msg);
}

static void heard_qr_cb(lv_event_t*) {
  char u[200];
  mesh_api::SelfInfo s = mesh_api::self();
  int o = snprintf(u, sizeof u, "%s/#heard?node=", net::api_base());
  for (int i = 0; i < 32 && o < (int)sizeof u - 2; i++) o += snprintf(u + o, sizeof u - o, "%02x", s.pub_key[i]);
  open_qr("Mes réceptions", u);
}

static const char* relay_name(const char* prefix) {
  size_t n = strlen(prefix);
  for (int i = 0; i < M->near.n; i++) if (!strncmp(M->near.r[i].pk, prefix, n)) return M->near.r[i].name;
  const DirEntry* e = n >= 8 ? dir_find(directory(), key_id(prefix)) : nullptr;
  return e ? e->name : nullptr;
}

static void build_heard(lv_obj_t* col) {
  const Heard& h = M->heard;
  if (no_data(col, D_HEARD)) return;
  char s[96], v[24];
  lv_obj_t* hero = ui::card(col);
  lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(hero, 10, 0);
  lv_obj_set_style_pad_row(hero, 2, 0);
  if (!h.receptions) {
    text(hero, "Personne ne vous a entendu", ui::font_title, ui::color::warn);
    wrap(hero, "Aucune de vos annonces n’a été captée ces 7 derniers jours. Annoncez-vous, puis revenez dans quelques minutes.",
         ui::font_small, ui::color::text_dim);
    lv_obj_t* b = ui::button(hero, "Envoyer une annonce", true, advert_cb, nullptr);
    lv_obj_set_style_margin_top(b, 6, 0);
    ui::focus(b);
    return;
  }
  text(hero, "Oui, le réseau vous entend", ui::font_title, ui::color::ok);
  long ago = h.last && clock_ok() && mesh_api::now() >= h.last ? (long)(mesh_api::now() - h.last) : -1;
  if (ago >= 0) { fmt_ago(v, sizeof v, ago); snprintf(s, sizeof s, "Dernière réception %s", v); text(hero, s, ui::font_body, ui::color::text); }
  snprintf(s, sizeof s, "%d annonce%s captée%s %d fois en 7 jours", h.adverts, h.adverts > 1 ? "s" : "",
           h.adverts > 1 ? "s" : "", h.receptions);
  text(hero, s, ui::font_small, ui::color::text_dim);

  ui::section(col, "CAPTÉ PAR");
  for (int i = 0; i < h.nobs; i++) {
    const HeardBy& o = h.obs[i];
    char snr[40] = "";
    if (!isnan(o.best_snr)) { fmt_dec(v, sizeof v, o.best_snr, 1); snprintf(snr, sizeof snr, " · SNR %s dB", v); }
    if (o.min_hops == 0) snprintf(s, sizeof s, "En direct%s", snr);
    else snprintf(s, sizeof s, "Via %d relais%s", o.min_hops, snr);
    snprintf(v, sizeof v, "%d×", o.count);
    row_dot(oneline(ui::row(col, LV_SYMBOL_BULLET, o.name, s, v, nullptr, nullptr)), o.min_hops == 0 ? ui::color::ok : ui::color::text_faint);
  }
  if (h.nrelays) {
    ui::section(col, "PREMIERS RELAIS");
    for (int i = 0; i < h.nrelays; i++) {
      const char* nm = relay_name(h.relays[i].prefix);
      char title[48];
      snprintf(title, sizeof title, "%s", nm ? nm : "Répéteur inconnu");
      snprintf(s, sizeof s, "Préfixe %s", h.relays[i].prefix);
      snprintf(v, sizeof v, "%d×", h.relays[i].count);
      row_icon_color(oneline(ui::row(col, LV_SYMBOL_SHUFFLE, title, s, v, nullptr, nullptr)), ui::color::text_dim);
    }
  }
  lv_obj_t* end = plain(col, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_ver(end, 6, 0);
  lv_obj_set_style_pad_column(end, 8, 0);
  lv_obj_set_flex_align(end, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  ui::button(end, "Envoyer une annonce", false, advert_cb, nullptr);
  ui::button(end, "Partager", false, share_cb, nullptr);
  ui::icon_button(end, ui::icon::QR, heard_qr_cb, nullptr);
}

static void near_cb(lv_event_t* e) {
  const Repeater* r = (const Repeater*)lv_event_get_user_data(e);
  open_card(r->pk, r->name);
}

static void build_near(lv_obj_t* col) {
  float lat, lon;
  if (!M->near.fetched && !position(lat, lon)) {
    ui::empty_state(col, LV_SYMBOL_GPS, "Position inconnue", "Activez le GPS ou indiquez votre position dans Réglages.");
    return;
  }
  if (no_data(col, D_NEAR)) return;
  if (!M->near.n) {
    ui::empty_state(col, LV_SYMBOL_GPS, "Aucun répéteur connu", "bemeshlink.app ne connaît aucun répéteur autour de cette position.");
    return;
  }
  if (!position(lat, lon)) { lat = M->near.lat; lon = M->near.lon; }   // distances from where I am now
  for (int i = 0; i < M->near.n; i++) {
    const Repeater& r = M->near.r[i];
    char s[96], km[16], v[32];
    if (r.observers) snprintf(s, sizeof s, "%s · %d observateur%s", status_fr(r.status), r.observers, r.observers > 1 ? "s" : "");
    else snprintf(s, sizeof s, "%s", status_fr(r.status));
    fmt_km(km, sizeof km, distance_km(lat, lon, r.lat, r.lon));
    snprintf(v, sizeof v, "%s %s", km, bearing_fr(lat, lon, r.lat, r.lon));
    row_dot(oneline(ui::row(col, LV_SYMBOL_BULLET, r.name[0] ? r.name : "Sans nom", s, v, near_cb, (void*)&r)), status_color(r.status));
  }
}

static void build_reach(lv_obj_t* col) {
  float lat, lon;
  const Reach& r = M->reach;
  if (!r.fetched && !position(lat, lon)) {
    ui::empty_state(col, LV_SYMBOL_GPS, "Position inconnue", "Activez le GPS ou indiquez votre position dans Réglages.");
    return;
  }
  if (no_data(col, D_REACH)) return;
  if (r.status == 400) {
    lv_obj_t* e = ui::empty_state(col, LV_SYMBOL_GPS, "Hors de la zone calculée",
                                  "La portée est estimée jusqu’à 60 km du centre du réseau. Votre position est plus loin.");
    lv_obj_set_style_pad_row(e, 6, 0);
    ui::button(e, "Voir les répéteurs proches", false, go_near, nullptr);
    return;
  }
  if (r.status != 200) {
    ui::empty_state(col, LV_SYMBOL_WIFI, "Estimation indisponible", "La carte de portée n’est pas prête. Réessayez plus tard.");
    return;
  }
  char s[96], v[16];
  lv_obj_t* hero = reading_card(col);
  lv_obj_set_style_pad_all(hero, 10, 0);
  lv_obj_set_style_pad_row(hero, 6, 0);
  lv_obj_t* top = plain(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(top, 10, 0);
  pct(v, sizeof v, r.street);
  text(top, v, ui::font_display, ui::color::text);
  lv_obj_t* cap = wrap(top, "de chances d’atteindre le réseau depuis la rue", ui::font_small, ui::color::text_dim);
  lv_obj_set_width(cap, 0);
  lv_obj_set_flex_grow(cap, 1);
  struct { const char* name; float p; } dev[3] = {{"Rue", r.street}, {"Fenêtre", r.window}, {"Toit", r.roof}};
  for (auto& d : dev) {
    lv_obj_t* line = plain(hero, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line, 8, 0);
    lv_obj_set_width(text(line, d.name, ui::font_small, ui::color::text_dim), 56);
    meter(line, d.p, d.p >= 0.7f ? ui::color::ok : d.p >= 0.3f ? ui::color::warn : ui::color::danger);
    pct(v, sizeof v, d.p);
    lv_obj_t* pv = text(line, v, ui::font_small, ui::color::text);
    lv_obj_set_width(pv, 40);
    lv_obj_set_style_text_align(pv, LV_TEXT_ALIGN_RIGHT, 0);
  }
  const char* tip = !strcmp(r.advice, "street") ? "Bonne couverture, même dans la rue."
                  : !strcmp(r.advice, "window") ? "Conseil : placez-vous près d’une fenêtre."
                  : !strcmp(r.advice, "roof") ? "Conseil : une antenne en hauteur change tout." : nullptr;
  if (tip) wrap(hero, tip, ui::font_small, ui::color::accent);
  wrap(hero, "Calculé avec votre position, envoyée à 10 m près à bemeshlink.app.", ui::font_small, ui::color::text_faint);
  if (r.nbest) {
    ui::section(col, "MEILLEURS RELAIS ICI");
    for (int i = 0; i < r.nbest; i++) {
      const ReachBest& b = r.best[i];
      char km[16];
      pct(v, sizeof v, b.p);
      snprintf(s, sizeof s, "%s depuis la rue", v);
      fmt_km(km, sizeof km, b.km);
      char val[24];
      snprintf(val, sizeof val, "%s %s", km, dir_fr(b.dir));
      row_dot(oneline(ui::row(col, LV_SYMBOL_BULLET, b.name, s, val, nullptr, nullptr)), ui::color::accent);
    }
  }
  oneline(ui::row(col, ui::icon::LINK, "Partager cette estimation", "Message dans un canal", nullptr, share_cb, nullptr));
}

// ---------------------------------------------------------------- app plumbing

#ifdef BML_SIM
// Simulator only: keys that put the screen in states the fixtures cannot reach.
// '!' Wi-Fi on/off, '0' forget everything (first start), '4' reach answered 400, 'h' not heard,
// 'n' no alerts, 'e' server errors, 'a' data two hours older.
static void sim_key(lv_event_t* e) {
  uint32_t k = lv_event_get_key(e);
  if (k == '!') net::set_enabled(!net::enabled());
  else if (k == '0') { memset(M, 0, sizeof *M); memset(J, 0, sizeof J); for (auto f : FILES) sys::file_remove(f); }
  else if (k == '4') { M->reach.status = 400; M->reach.nbest = 0; }
  else if (k == 'h') { M->heard.receptions = M->heard.observers = 0; M->heard.nobs = M->heard.nrelays = 0; }
  else if (k == 'n') M->ov.nproblems = 0;
  else if (k == 'e') for (auto& j : J) j.err = 503;
  else if (k == 'a') for (int d = 0; d < D_COUNT; d++) *(uint32_t*)data_of(d) -= 2 * 3600 + 600;
  else return;
  lv_async_call([](void*) { if (g_root) render(); }, nullptr);
}
#endif

void netapp::render(int focus) {
  if (!g_root) return;
  lv_group_t* g = ui::group();
  if (focus == -2) {
    lv_obj_t* f = lv_group_get_focused(g);
    focus = -1;
    for (uint32_t i = 0; f && i < lv_group_get_obj_count(g); i++) if (lv_group_get_obj_by_index(g, i) == f) focus = i;
  }
  lv_group_remove_all_objs(g);
  lv_obj_clean(g_root);

  static const char* const TITLES[] = {"Réseau", "Alertes", "Suis-je entendu ?", "Répéteurs proches", "Portée ici"};
  char fresh[48];
  int d = view_dataset();
  fresh_text(fresh, sizeof fresh, d);
  if (g_view > V_REACH) fresh[0] = 0;
  lv_obj_t* h = ui::header(g_root, g_view > V_REACH ? pages_title(g_view) : TITLES[g_view], fresh);
  g_fresh = lv_obj_get_child(h, -1);
  if (g_view <= V_REACH) stale_banner(g_root, d);
  lv_obj_t* col = ui::column(g_root);
  lv_obj_set_style_pad_all(col, 8, 0);
  lv_obj_set_style_pad_row(col, 6, 0);
  switch (g_view) {
    case V_OVERVIEW: build_overview(col); break;
    case V_ALERTS: build_alerts(col); break;
    case V_HEARD: build_heard(col); break;
    case V_NEAR: build_near(col); break;
    case V_REACH: build_reach(col); break;
    default: pages_build(g_view, col); break;
  }
  uint32_t n = lv_group_get_obj_count(g);
  // the kit's rows do not scroll themselves into view yet
  for (uint32_t i = 0; i < n; i++) lv_obj_add_flag(lv_group_get_obj_by_index(g, i), LV_OBJ_FLAG_SCROLL_ON_FOCUS);
#ifdef BML_SIM
  for (uint32_t i = 0; i < n; i++) lv_obj_add_event_cb(lv_group_get_obj_by_index(g, i), sim_key, LV_EVENT_KEY, nullptr);
#endif
  if (focus >= 0 && (uint32_t)focus < n) lv_group_focus_obj(lv_group_get_obj_by_index(g, focus));
  else if (n) lv_group_focus_obj(lv_group_get_obj_by_index(g, 0));
  lv_obj_scroll_to_y(col, 0, LV_ANIM_OFF);
  if (lv_obj_t* fo = lv_group_get_focused(g)) lv_obj_scroll_to_view_recursive(fo, LV_ANIM_OFF);
}

void netapp::open_view(View v) {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  int focus = 0;
  for (uint32_t i = 0; f && i < lv_group_get_obj_count(ui::group()); i++)
    if (lv_group_get_obj_by_index(ui::group(), i) == f) focus = i;
  if (g_depth == 6) { memmove(g_stack, g_stack + 1, 5 * sizeof *g_stack); g_depth = 5; }
  g_stack[g_depth++] = {g_view, focus};
  g_view = v;
  if (v == V_ALERTS) { ack_all(M->ov); update_badge(); save(D_OV); }
  render(-1);
  tick(true);
}

static void create(lv_obj_t* root) {
  g_root = root;
  const char* arg = ui::open_arg();
  View v = !strcmp(arg, "alerts") ? V_ALERTS : !strcmp(arg, "heard") ? V_HEARD : !strcmp(arg, "near") ? V_NEAR
         : !strcmp(arg, "reach") ? V_REACH : !strcmp(arg, "watch") ? V_WATCH : V_OVERVIEW;
  if (!ui::came_back()) { g_resume = V_OVERVIEW; g_direct = false; }
  if (arg[0]) { g_view = v; g_depth = 0; if (v != V_OVERVIEW) g_stack[g_depth++] = {V_OVERVIEW, 0}; }
  else g_view = g_resume;
  g_resume = V_OVERVIEW;
  if (!M) { ui::empty_state(ui::column(root), LV_SYMBOL_WARNING, "Mémoire insuffisante", "Redémarrez l’appareil."); return; }
  if (g_view == V_ALERTS) { ack_all(M->ov); update_badge(); }
  if (!strncmp(arg, "rep:", 4) && strlen(arg + 4) == 64) { g_view = V_OVERVIEW; g_depth = 0; g_direct = true; open_card(arg + 4, ""); }
  else render(-1);
  g_timer = lv_timer_create(update_fresh, 30000, nullptr);
  tick(true);
}

static void destroy() {
  g_root = nullptr;
  g_fresh = nullptr;
  if (g_timer) { lv_timer_delete(g_timer); g_timer = nullptr; }
}

static bool on_back() {
  if (!g_root || g_view == V_OVERVIEW || (g_direct && g_view == V_CARD && g_depth <= 1)) return false;
  int focus = 0;
  if (g_depth) { g_depth--; g_view = g_stack[g_depth].view; focus = g_stack[g_depth].focus; }
  else g_view = V_OVERVIEW;
  render(focus);
  return true;
}

static void boot() {
  M = (Model*)calloc(1, sizeof(Model));
  if (!M) return;
  for (int d = 0; d < D_COUNT; d++) load(d);
  g_dir = (Directory*)calloc(1, sizeof(Directory));
  uint32_t n = sys::file_size(DIR_FILE);
  if (g_dir && n >= 8 + offsetof(Directory, e) && n <= 8 + sizeof(Directory)) load_blob(DIR_FILE, g_dir, n - 8);
  if (g_dir && (g_dir->n > DIR_MAX || offsetof(Directory, e) + g_dir->n * sizeof(DirEntry) > n - 8)) g_dir->n = 0;
  pages_boot();
  update_badge();
}

static void bg_loop() {
  static uint32_t last;
  uint32_t now = sys::millis();
  if (now - last < 1000) return;
  last = now;
  if (!power::eco()) { tick(false); pages_loop(); }   // economy: refresh only while the app is open
}

App app_network = {"network", "Réseau", LV_SYMBOL_EYE_OPEN, 0, create, destroy, on_back, boot, bg_loop, false};
