// Carte: offline raster map from the SD card (bundles from bemeshlink.app), my position, mesh
// contacts, the bemeshlink.app repeaters with their health, and the wardrive trail.
//
// Input: the trackball pans (all four directions, left included), its click selects what sits under
// the reticle or opens the menu; keys: i/o or +/- zoom, c centre, w wardrive trail, m menu, q or
// backspace quit. Touch: drag to pan, tap a marker, floating buttons. Everything the buttons do is in
// the menu too. ui::open("map", "wardrive") shows the trail layer and frames the trail.
#include "ui/ui.h"
#include "core/gps.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/settings.h"
#include "core/storage.h"
#include "core/sys.h"
#include "map_app.h"
#include "map_core.h"
#include "map_data.h"
#include "map_live.h"
#include "map_tiles.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace mapcore;

namespace {

constexpr int MW = ui::W, MH = ui::H - ui::STATUS_H;   // map area: 320 x 220
constexpr int BTN = 32, EDGE = 8;

enum Layer : uint32_t { L_CONTACTS = 1, L_NETWORK = 2, L_TRAIL = 4, L_ONLINE = 8, L_LIVE = 16 };

// ---- view state (kept across openings) ----
int g_z = 15;
double g_cx, g_cy;            // map centre in world pixels at g_z
bool g_view_set;
uint32_t g_layers = L_CONTACTS | L_NETWORK | L_TRAIL | L_ONLINE | L_LIVE;
bool g_follow;
bool g_has_pin;
double g_pin_lat, g_pin_lon;

// ---- screen objects (null while closed) ----
lv_obj_t* g_root;
lv_obj_t* g_map;
lv_obj_t *g_sent_prev, *g_sent_next;   // invisible focus neighbours: the trackball's up/down
lv_obj_t* g_chip;
lv_obj_t* g_locate;
lv_obj_t* g_menu;
lv_obj_t* g_card;
lv_obj_t* g_layers_panel;
lv_obj_t* g_empty;
lv_obj_t* g_legend;
lv_timer_t* g_timer;
bool g_quitting;

struct Vis { int slot; int16_t sx, sy; };
Vis g_vis[9];
int g_nvis;
lv_image_dsc_t g_dsc[maptiles::SLOTS];
bool g_tiles_ok;              // cache memory available

uint32_t g_reticle_until;     // reticle shows for a while after trackball or key use
uint32_t g_last_pan;
int g_pan_streak;
lv_point_t g_press_at;
bool g_dragged;

// selection: kind + index into its list
enum SelKind : uint8_t { S_NONE, S_CONTACT, S_NODE, S_PIN, S_ME };
SelKind g_sel;
int g_sel_i;
bool g_contacts_dirty = true;

// ------------------------------------------------------------------ helpers
void set_center(double lat, double lon) {
  g_cx = lon_to_x(lon, g_z);
  g_cy = lat_to_y(lat, g_z);
  g_view_set = true;
}
double center_lat() { return y_to_lat(g_cy, g_z); }
double center_lon() { return x_to_lon(g_cx, g_z); }

// ---- projection cache ----
// The Mercator projection is double-precision trigonometry, which the ESP32-S3 does in software: far
// too slow to redo for a thousand repeaters and a 4000-point trail on every redraw (LVGL calls the
// draw callback once per 40-line strip). Every listed point is projected once, when its list changes,
// to world units at zoom 22; a shift then gives its pixel at any zoom.
struct P { int32_t x, y; };
constexpr int P_SHIFT = 22;
P *g_pnode, *g_pcontact, *g_ptrail;
bool* g_contact_dup;          // a repeater contact the network list already draws
int g_np_node = -1, g_np_contact = -1, g_np_trail = -1;
uint32_t g_np_trail_gen;
bool g_proj_dirty = true;   // the repeaters or contacts changed; the trail goes by trail_gen()
uint32_t g_live_version = ~0u;   // maplive::version() the live layer was matched for; ~0 = match again

P project(double lat, double lon) {
  return {(int32_t)lon_to_x(lon, P_SHIFT), (int32_t)lat_to_y(lat, P_SHIFT)};
}

void ensure_projection() {
  // a running session appends a ping at a time: project the new trail points alone
  int nt = mapdata::trail_count();
  if (nt != g_np_trail || mapdata::trail_gen() != g_np_trail_gen) {
    int from = mapdata::trail_gen() == g_np_trail_gen && g_np_trail > 0 && nt > g_np_trail ? g_np_trail : 0;
    g_np_trail_gen = mapdata::trail_gen();
    g_ptrail = (P*)realloc(g_ptrail, sizeof(P) * (nt + 1));
    if (!g_ptrail) nt = 0;
    const TrailPoint* t = mapdata::trail();
    for (int i = from; i < nt; i++) g_ptrail[i] = project(t[i].lat, t[i].lon);
    g_np_trail = nt;
  }
  int nn = mapdata::net_count(), nc = mapdata::contact_count();
  if (!g_proj_dirty && nn == g_np_node && nc == g_np_contact) return;
  g_proj_dirty = false;
  g_pnode = (P*)realloc(g_pnode, sizeof(P) * (nn + 1));
  g_pcontact = (P*)realloc(g_pcontact, sizeof(P) * (nc + 1));
  g_contact_dup = (bool*)realloc(g_contact_dup, nc + 1);
  if (!g_pnode || !g_pcontact || !g_contact_dup) { g_np_node = g_np_contact = 0; return; }
  const Node* n = mapdata::net_nodes();
  for (int i = 0; i < nn; i++) g_pnode[i] = project(n[i].lat, n[i].lon);
  const mapdata::Contact* k = mapdata::contacts();
  for (int i = 0; i < nc; i++) {
    g_pcontact[i] = project(k[i].lat, k[i].lon);
    g_contact_dup[i] = false;
    if (k[i].type != mesh_api::TYPE_CHAT)
      for (int j = 0; j < nn && !g_contact_dup[i]; j++) g_contact_dup[i] = memcmp(k[i].key, n[j].key, 4) == 0;
  }
  g_np_node = nn; g_np_contact = nc;
  g_live_version = ~0u;
}

void free_projection() {
  free(g_pnode); free(g_pcontact); free(g_ptrail); free(g_contact_dup);
  g_pnode = g_pcontact = g_ptrail = nullptr;
  g_contact_dup = nullptr;
  g_np_node = g_np_contact = g_np_trail = -1;
}

// Top-left corner of the view in pixels at g_z, set once per draw or hit test.
int32_t g_left, g_top;
void view_origin() {
  g_left = (int32_t)lround(g_cx - MW / 2.0);
  g_top = (int32_t)lround(g_cy - MH / 2.0);
}
// Screen position of a cached point; integer arithmetic only.
inline bool to_screen(const P& p, int margin, int& x, int& y) {
  x = (p.x >> (P_SHIFT - g_z)) - g_left;
  y = (p.y >> (P_SHIFT - g_z)) - g_top;
  return x >= -margin && x < MW + margin && y >= -margin && y < MH + margin;
}

// ---- live network: the stations heard in the last minutes, matched to a marker ----
// A path hash is one byte of a key: of the repeaters that share it, the one nearest to me is the one
// I hear. Resolved again when the lists or the table change.
struct Live { bool known; P p; const char* name; };
Live g_live[maplive::MAX];
bool g_have_me;
P g_me;

void resolve_live() {
  gps::Fix f = gps::fix();
  mesh_api::SelfInfo me = mesh_api::self();
  g_have_me = f.valid || me.lat != 0 || me.lon != 0;
  g_me = f.valid ? project(f.lat, f.lon) : g_have_me ? project(me.lat, me.lon) : project(center_lat(), center_lon());
  const maplive::Heard* h = maplive::table();
  const Node* n = mapdata::net_nodes();
  const mapdata::Contact* k = mapdata::contacts();
  for (int e = 0; e < maplive::MAX; e++) {
    g_live[e].known = false;
    if (!h[e].count) continue;
    int64_t best = INT64_MAX;
    auto consider = [&](const uint8_t* key, const P& p, const char* name) {
      if (memcmp(key, h[e].id, h[e].id_len) != 0) return;
      int64_t dx = p.x - g_me.x, dy = p.y - g_me.y, d = dx * dx + dy * dy;
      if (d < best) { best = d; g_live[e] = {true, p, name}; }
    };
    for (int i = 0; i < g_np_node; i++) consider(n[i].key, g_pnode[i], n[i].name);
    for (int i = 0; i < g_np_contact; i++)
      if (k[i].type != mesh_api::TYPE_CHAT) consider(k[i].key, g_pcontact[i], k[i].name);
  }
  g_live_version = maplive::version();
}

bool is_live(const P& p, uint32_t now) {   // its name is drawn by the live layer, with the signal
  if (!(g_layers & L_LIVE)) return false;
  const maplive::Heard* h = maplive::table();
  for (int e = 0; e < maplive::MAX; e++)
    if (g_live[e].known && h[e].count && now - h[e].at_ms < maplive::KEEP_MS && g_live[e].p.x == p.x && g_live[e].p.y == p.y) return true;
  return false;
}

// Screen position (relative to the map object) of a lat/lon.
bool to_screen(double lat, double lon, int margin, int& x, int& y) {
  double px = lon_to_x(lon, g_z) - g_cx + MW / 2.0, py = lat_to_y(lat, g_z) - g_cy + MH / 2.0;
  x = (int)lround(px);
  y = (int)lround(py);
  return px >= -margin && px < MW + margin && py >= -margin && py < MH + margin;
}

void save_view() {
  settings::set_int("map_lat", (int32_t)lround(center_lat() * 1e6));
  settings::set_int("map_lon", (int32_t)lround(center_lon() * 1e6));
  settings::set_int("map_z", g_z);
  settings::set_int("map_layers", (int32_t)g_layers);
}

void invalidate() { if (g_map) lv_obj_invalidate(g_map); }

void update_tiles() {
  if (!g_tiles_ok) { g_nvis = 0; return; }
  double left = g_cx - MW / 2.0, top = g_cy - MH / 2.0;
  int64_t tx0 = (int64_t)floor(left / TILE), ty0 = (int64_t)floor(top / TILE);
  int64_t tx1 = (int64_t)floor((left + MW - 1) / TILE), ty1 = (int64_t)floor((top + MH - 1) / TILE);
  int64_t n = 1LL << g_z;
  // centre tile first: it is the one the user looks at
  struct C { int64_t x, y; double d; } cand[9];
  int nc = 0;
  for (int64_t ty = ty0; ty <= ty1; ty++)
    for (int64_t tx = tx0; tx <= tx1 && nc < 9; tx++) {
      double dx = (tx + 0.5) * TILE - g_cx, dy = (ty + 0.5) * TILE - g_cy;
      cand[nc++] = {tx, ty, dx * dx + dy * dy};
    }
  for (int i = 1; i < nc; i++)
    for (int j = i; j > 0 && cand[j].d < cand[j - 1].d; j--) { C t = cand[j]; cand[j] = cand[j - 1]; cand[j - 1] = t; }
  maptiles::frame_begin();
  g_nvis = 0;
  for (int i = nc - 1; i >= 0; i--) {   // ask for the far ones first: the loader serves the last asked first
    if (cand[i].y < 0 || cand[i].y >= n) continue;
    int64_t wx = ((cand[i].x % n) + n) % n;
    int slot = maptiles::want(g_z, (uint32_t)wx, (uint32_t)cand[i].y);
    g_vis[g_nvis++] = {slot, (int16_t)lround(cand[i].x * TILE - left), (int16_t)lround(cand[i].y * TILE - top)};
  }
  maptiles::frame_end();
}

void moved() {
  update_tiles();
  invalidate();
}

void clamp_center() {
  double world = (double)TILE * (1u << g_z);
  if (g_cy < 0) g_cy = 0;
  if (g_cy > world) g_cy = world;
  g_cx = fmod(fmod(g_cx, world) + world, world);
}

void pan(int dx, int dy) {
  g_cx += dx;
  g_cy += dy;
  g_follow = false;
  clamp_center();
  moved();
}

void zoom_to(int z) {
  if (z < MIN_Z) z = MIN_Z;
  if (z > MAX_Z) z = MAX_Z;
  if (z == g_z) return;
  double lat = center_lat(), lon = center_lon();
  g_z = z;
  set_center(lat, lon);
  moved();
}

void refresh_chrome();

void center_on_me() {
  gps::Fix f = gps::fix();
  if (f.valid) {
    g_follow = true;
    if (g_z < 15) g_z = 15;
    set_center(f.lat, f.lon);
    moved();
  } else {
    mesh_api::SelfInfo s = mesh_api::self();
    if (s.lat != 0 || s.lon != 0) {
      set_center(s.lat, s.lon);
      moved();
      ui::toast("Pas de fix GPS : position annoncée", ui::Toast::Info);
    } else {
      ui::toast(gps::enabled() ? "Recherche du GPS…" : "Le GPS est coupé", ui::Toast::Warn);
    }
  }
  refresh_chrome();
}

// Frames the whole wardrive trail; false when there is none.
bool fit_trail() {
  ensure_projection();
  if (g_np_trail <= 0) return false;
  P lo = g_ptrail[0], hi = lo;
  for (int i = 1; i < g_np_trail; i++) {
    const P& p = g_ptrail[i];
    if (p.x < lo.x) lo.x = p.x;
    if (p.y < lo.y) lo.y = p.y;
    if (p.x > hi.x) hi.x = p.x;
    if (p.y > hi.y) hi.y = p.y;
  }
  // clear of the floating buttons on both sides, of the chip, and of the legend over the scale bar
  lv_obj_update_layout(g_legend);
  int lh = lv_obj_get_height(g_legend) + 4;
  g_z = fit_zoom(hi.x - lo.x, hi.y - lo.y, MW - 2 * (EDGE + BTN + EDGE), MH - 2 * (EDGE + BTN) - lh, 16);
  double s = (double)(1 << (P_SHIFT - g_z));
  g_cx = (lo.x + (double)(hi.x - lo.x) / 2) / s;
  g_cy = (lo.y + (double)(hi.y - lo.y) / 2) / s + lh / 2;
  g_view_set = true;
  g_follow = false;
  g_layers |= L_TRAIL;
  moved();
  refresh_chrome();
  return true;
}

void show_trail() {
  if (mapdata::trail_changed()) mapdata::trail_load();   // not polled while the layer is off
  if (!fit_trail()) ui::toast("Pas encore de trace wardrive", ui::Toast::Info);
}

// ------------------------------------------------------------------ marker lookup
struct Hit { SelKind kind; int i; int d2; };

Hit hit_test(int x, int y, int radius) {
  Hit best{S_NONE, -1, radius * radius + 1};
  ensure_projection();
  view_origin();
  auto consider = [&](SelKind k, int i, bool in, int sx, int sy) {
    if (!in) return;
    int d2 = (sx - x) * (sx - x) + (sy - y) * (sy - y);
    if (d2 < best.d2) best = {k, i, d2};
  };
  int sx, sy;
  if (g_layers & L_CONTACTS)
    for (int i = 0; i < g_np_contact; i++) consider(S_CONTACT, i, to_screen(g_pcontact[i], radius, sx, sy), sx, sy);
  if (g_layers & L_NETWORK)
    for (int i = 0; i < g_np_node; i++) consider(S_NODE, i, to_screen(g_pnode[i], radius, sx, sy), sx, sy);
  // a pin dropped on a marker ("Voir sur la carte") must not hide it: the marker wins
  if (g_has_pin && best.kind == S_NONE) consider(S_PIN, 0, to_screen(g_pin_lat, g_pin_lon, radius, sx, sy), sx, sy);
  return best;
}

// ------------------------------------------------------------------ drawing
// Trail dots by trail_level(): red when nobody heard the ping, then green, brighter as the signal gets
// stronger.
lv_color_t trail_color(int level) {
  return level == 0 ? ui::color::danger : level == 1 ? lv_color_mix(ui::color::ok, ui::color::bg, 165)
       : level == 2 ? ui::color::ok : lv_color_lighten(ui::color::ok, 120);
}

lv_color_t status_color(uint8_t st) {
  return st == NS_UP ? ui::color::ok : st == NS_UNCERTAIN ? ui::color::warn : st == NS_DOWN ? ui::color::danger : ui::color::text_faint;
}

void fill_rect(lv_layer_t* layer, int x1, int y1, int x2, int y2, lv_color_t c, lv_opa_t opa, int radius) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = c;
  d.bg_opa = opa;
  d.radius = radius;
  lv_area_t a = {x1, y1, x2, y2};
  lv_draw_rect(layer, &d, &a);
}

// A marker: filled shape with a ring of the map's background colour so it reads on any tile.
void marker(lv_layer_t* layer, int x, int y, int size, lv_color_t c, bool square, bool hollow) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = square ? 2 : LV_RADIUS_CIRCLE;
  d.bg_color = hollow ? ui::color::bg : c;
  d.bg_opa = LV_OPA_COVER;
  d.border_color = hollow ? c : ui::color::bg;
  d.border_width = hollow ? 2 : 1;
  d.border_opa = LV_OPA_COVER;
  int h = size / 2;
  lv_area_t a = {x - h, y - h, x - h + size - 1, y - h + size - 1};
  lv_draw_rect(layer, &d, &a);
}

void ring(lv_layer_t* layer, int x, int y, int r, lv_color_t c, int w, lv_opa_t opa) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.bg_opa = LV_OPA_TRANSP;
  d.border_color = c;
  d.border_width = w;
  d.border_opa = opa;
  lv_area_t a = {x - r, y - r, x + r, y + r};
  lv_draw_rect(layer, &d, &a);
}

void line(lv_layer_t* layer, int x1, int y1, int x2, int y2, lv_color_t c, int w, lv_opa_t opa) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.p1.x = x1; d.p1.y = y1; d.p2.x = x2; d.p2.y = y2;
  d.color = c;
  d.width = w;
  d.opa = opa;
  d.round_start = d.round_end = 1;
  lv_draw_line(layer, &d);
}

void text(lv_layer_t* layer, int x, int y, const char* s, lv_color_t c, const lv_font_t* f, int max_w = 160) {
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.text = s;
  d.font = f;
  d.color = c;
  d.text_local = 1;
  lv_area_t a = {x, y, x + max_w, y + lv_font_get_line_height(f)};
  lv_draw_label(layer, &d, &a);
}

// Names next to markers, placed greedily so they never overlap.
struct Label { lv_area_t a; };
Label g_labels[24];
int g_nlabels;

void label_at(lv_layer_t* layer, int ox, int oy, int mx, int my, const char* name, bool strong, int max_w = 120) {
  if (g_nlabels >= (int)(sizeof g_labels / sizeof g_labels[0])) return;
  lv_point_t sz;
  lv_text_get_size(&sz, name, ui::font_small, 0, 0, max_w, LV_TEXT_FLAG_NONE);
  int w = sz.x > max_w ? max_w : sz.x, h = sz.y;
  lv_area_t a = {ox + mx + 8, oy + my - h / 2, ox + mx + 8 + w + 4, oy + my - h / 2 + h};
  if (a.x2 > ox + MW - 4) { a.x1 = ox + mx - 8 - w - 4; a.x2 = ox + mx - 8; }
  for (int i = 0; i < g_nlabels; i++)
    if (a.x1 <= g_labels[i].a.x2 && a.x2 >= g_labels[i].a.x1 && a.y1 <= g_labels[i].a.y2 && a.y2 >= g_labels[i].a.y1) return;
  g_labels[g_nlabels++] = {a};
  fill_rect(layer, a.x1, a.y1, a.x2, a.y2, ui::color::bg, LV_OPA_60, 3);
  text(layer, a.x1 + 2, a.y1, name, strong ? ui::color::text : ui::color::text_dim, ui::font_small, w);
}

bool key_matches(const uint8_t* a, const uint8_t* b) { return memcmp(a, b, 4) == 0; }

void draw_cb(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_coords((lv_obj_t*)lv_event_get_current_target(e), &c);
  const int ox = c.x1, oy = c.y1;

  // ---- tiles ----
  fill_rect(layer, c.x1, c.y1, c.x2, c.y2, ui::color::bg, LV_OPA_COVER, 0);
  for (int i = 0; i < g_nvis; i++) {
    const Vis& v = g_vis[i];
    const uint16_t* px = maptiles::pixels(v.slot);
    lv_area_t a = {ox + v.sx, oy + v.sy, ox + v.sx + TILE - 1, oy + v.sy + TILE - 1};
    if (px) {
      lv_image_dsc_t& d = g_dsc[v.slot];
      d.data = (const uint8_t*)px;
      lv_draw_image_dsc_t id;
      lv_draw_image_dsc_init(&id);
      id.src = &d;
      lv_draw_image(layer, &id, &a);
    } else {
      maptiles::State st = maptiles::state(v.slot);
      bool waiting = st == maptiles::State::Queued || st == maptiles::State::Loading || st == maptiles::State::Fetching;
      fill_rect(layer, a.x1, a.y1, a.x2, a.y2, waiting ? ui::color::surface : ui::color::bg, LV_OPA_COVER, 0);
      // a quiet grid so an empty area still shows movement while panning
      for (int k = 0; k < TILE; k += 64) {
        fill_rect(layer, a.x1 + k, a.y1, a.x1 + k, a.y2, ui::color::surface2, LV_OPA_50, 0);
        fill_rect(layer, a.x1, a.y1 + k, a.x2, a.y1 + k, ui::color::surface2, LV_OPA_50, 0);
      }
    }
  }

  g_nlabels = 0;
  // no name over the legend and the scale bar, bottom left
  g_labels[g_nlabels++] = {{ox, oy + MH - (g_legend && !lv_obj_has_flag(g_legend, LV_OBJ_FLAG_HIDDEN) ? 64 : 34), ox + 180, oy + MH}};
  const bool names = g_z >= 15;
  const double mpp = meters_per_pixel(center_lat(), g_z);

  ensure_projection();
  view_origin();
  // what this strip can show: markers outside it are skipped (labels are placed for the whole view,
  // so every strip agrees on which names fit)
  const lv_area_t clip = layer->_clip_area;
  auto in_strip = [&](int y, int r) { return oy + y + r >= clip.y1 && oy + y - r <= clip.y2; };

  // ---- live network, under the markers: a line from me to every station heard, coloured by its
  // signal and fading as the minutes pass ----
  const uint32_t now_ms = sys::millis();
  const maplive::Heard* heard = maplive::table();
  if (g_layers & L_LIVE) {
    if (g_live_version != maplive::version()) resolve_live();
    int mx, my;
    to_screen(g_me, 0, mx, my);
    for (int e = 0; e < maplive::MAX; e++) {
      uint32_t age = now_ms - heard[e].at_ms;
      int x, y;
      if (!g_live[e].known || !heard[e].count || age >= maplive::KEEP_MS || !g_have_me) continue;
      bool in = to_screen(g_live[e].p, 0, x, y);
      if (!in && (mx < 0 || mx >= MW || my < 0 || my >= MH)) continue;   // both ends off screen
      // LVGL lines take 16-bit-safe coordinates: keep a far end within reach
      if (abs(x - mx) > 4000 || abs(y - my) > 4000) continue;
      lv_color_t c = heard[e].snr >= 0 ? ui::color::ok : heard[e].snr >= -10 ? ui::color::warn : ui::color::danger;
      line(layer, ox + mx, oy + my, ox + x, oy + y, c, 2, (lv_opa_t)(220 - age * 150 / maplive::KEEP_MS));
    }
  }

  // ---- wardrive trail: a thin line along each outing, then one dot per ping, coloured by who heard it ----
  if ((g_layers & L_TRAIL) && g_np_trail > 0) {
    const TrailPoint* t = mapdata::trail();
    int px = 0, py = 0;
    bool prev_in = false;
    for (int i = 0; i < g_np_trail; i++) {
      int x, y;
      bool in = to_screen(g_ptrail[i], 40, x, y);
      bool joined = t[i].joined, last = i + 1 == g_np_trail || !t[i + 1].joined;
      int64_t d2 = (int64_t)(x - px) * (x - px) + (int64_t)(y - py) * (y - py);
      if (joined && in && prev_in && d2 < 9 && !last) continue;   // under 3 px: the next point carries the line on
      bool strip = (y > py ? y : py) + 2 >= clip.y1 - oy && (y < py ? y : py) - 2 <= clip.y2 - oy;
      // a joined pair is at most 2 km apart (TRAIL_JOIN_M): within LVGL's 16-bit coordinates at any zoom
      if (joined && (in || prev_in) && strip) line(layer, ox + px, oy + py, ox + x, oy + y, ui::color::text_dim, 1, LV_OPA_70);
      px = x; py = y; prev_in = in;
    }
    lv_color_t col[4];
    for (int l = 0; l < 4; l++) col[l] = trail_color(l);
    int lx = -100, ly = -100;
    int r = g_z >= 16 ? 4 : g_z >= 14 ? 3 : 2;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.border_color = ui::color::bg;   // a dark rim keeps the dot apart from the road under it
    d.border_width = r > 2;
    for (int i = 0; i < g_np_trail; i++) {
      int x, y;
      if (!to_screen(g_ptrail[i], 6, x, y)) continue;
      if (abs(x - lx) + abs(y - ly) < 2 * r && i != g_np_trail - 1) continue;   // decimate on screen
      lx = x; ly = y;
      if (!in_strip(y, r + 1)) continue;
      d.bg_color = col[trail_level(t[i])];
      lv_area_t a = {ox + x - r, oy + y - r, ox + x + r, oy + y + r};
      lv_draw_rect(layer, &d, &a);
    }
  }

  // ---- bemeshlink.app repeaters ----
  if (g_layers & L_NETWORK) {
    const Node* n = mapdata::net_nodes();
    for (int i = 0; i < g_np_node; i++) {
      int x, y;
      if (!to_screen(g_pnode[i], 8, x, y) || !in_strip(y, 6)) continue;
      marker(layer, ox + x, oy + y, g_z >= 13 ? 9 : 7, status_color(n[i].status), !n[i].room, false);
    }
    if (names)
      for (int i = 0; i < g_np_node; i++) {
        int x, y;
        if (to_screen(g_pnode[i], 0, x, y) && !is_live(g_pnode[i], now_ms)) label_at(layer, ox, oy, x, y, n[i].name, false);
      }
  }

  // ---- my contacts (blue); repeaters already drawn from the network list are skipped ----
  if (g_layers & L_CONTACTS) {
    const mapdata::Contact* k = mapdata::contacts();
    for (int i = 0; i < g_np_contact; i++) {
      int x, y;
      if ((g_contact_dup[i] && (g_layers & L_NETWORK)) || !to_screen(g_pcontact[i], 8, x, y)) continue;
      if (in_strip(y, 6))
        marker(layer, ox + x, oy + y, 9, ui::color::info, k[i].type == mesh_api::TYPE_REPEATER, k[i].type == mesh_api::TYPE_ROOM);
      if ((names || k[i].type == mesh_api::TYPE_CHAT) && !is_live(g_pcontact[i], now_ms)) label_at(layer, ox, oy, x, y, k[i].name, true);
    }
  }

  // ---- live network, over the markers: a yellow ring on every station heard, a pulse when a frame
  // has just arrived, and its name with the signal ----
  if (g_layers & L_LIVE)
    for (int e = 0; e < maplive::MAX; e++) {
      uint32_t age = now_ms - heard[e].at_ms;
      int x, y;
      if (!g_live[e].known || !heard[e].count || age >= maplive::KEEP_MS || !to_screen(g_live[e].p, 30, x, y)) continue;
      ring(layer, ox + x, oy + y, 8, ui::color::accent, 2, LV_OPA_COVER);
      if (age < 1500) ring(layer, ox + x, oy + y, 9 + (int)age * 18 / 1500, ui::color::accent, 2, (lv_opa_t)(200 - age * 200 / 1500));
      char lbl[48];
      snprintf(lbl, sizeof lbl, "%s  %+d dB", g_live[e].name, (int)lroundf(heard[e].snr));
      label_at(layer, ox, oy, x, y, lbl, true, 190);
    }

  // ---- pin from "at:lat,lon" ----
  if (g_has_pin) {
    int x, y;
    if (to_screen(g_pin_lat, g_pin_lon, 12, x, y)) {
      // white target, so it never reads as my position (yellow) or a selection (yellow ring)
      fill_rect(layer, ox + x - 9, oy + y - 9, ox + x + 9, oy + y + 9, ui::color::bg, LV_OPA_70, LV_RADIUS_CIRCLE);
      ring(layer, ox + x, oy + y, 8, ui::color::text, 2, LV_OPA_COVER);
      fill_rect(layer, ox + x - 2, oy + y - 2, ox + x + 2, oy + y + 2, ui::color::text, LV_OPA_COVER, LV_RADIUS_CIRCLE);
    }
  }

  // ---- me: accuracy halo, heading wedge, dot ----
  gps::Fix f = gps::fix();
  if (f.valid) {
    int x, y;
    if (to_screen(f.lat, f.lon, 60, x, y)) {
      int acc = (int)(f.hdop * 5.0 / mpp);
      if (acc > 10) {
        if (acc > 80) acc = 80;
        fill_rect(layer, ox + x - acc, oy + y - acc, ox + x + acc, oy + y + acc, ui::color::accent, LV_OPA_10, LV_RADIUS_CIRCLE);
      }
      if (f.speed_kmh > 2) {
        double a = f.course_deg * M_PI / 180.0, dx = sin(a), dy = -cos(a);
        lv_draw_triangle_dsc_t t;
        lv_draw_triangle_dsc_init(&t);
        t.bg_color = ui::color::accent;
        t.bg_opa = LV_OPA_COVER;
        t.p[0].x = ox + x + dx * 19; t.p[0].y = oy + y + dy * 19;
        t.p[1].x = ox + x + dy * 6 + dx * 4; t.p[1].y = oy + y - dx * 6 + dy * 4;
        t.p[2].x = ox + x - dy * 6 + dx * 4; t.p[2].y = oy + y + dx * 6 + dy * 4;
        lv_draw_triangle(layer, &t);
      }
      // yellow with a white rim: stands apart from the (amber) weak-signal dots of the trail
      fill_rect(layer, ox + x - 9, oy + y - 9, ox + x + 9, oy + y + 9, ui::color::bg, LV_OPA_50, LV_RADIUS_CIRCLE);
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.radius = LV_RADIUS_CIRCLE;
      d.bg_color = ui::color::accent;
      d.border_color = ui::color::text;
      d.border_width = 2;
      lv_area_t a = {ox + x - 7, oy + y - 7, ox + x + 7, oy + y + 7};
      lv_draw_rect(layer, &d, &a);
    }
  }

  // ---- selection and reticle ----
  auto sel_pos = [&](int& x, int& y) -> bool {
    if (g_sel == S_CONTACT && g_sel_i < mapdata::contact_count())
      return to_screen(mapdata::contacts()[g_sel_i].lat, mapdata::contacts()[g_sel_i].lon, 0, x, y);
    if (g_sel == S_NODE && g_sel_i < mapdata::net_count())
      return to_screen(mapdata::net_nodes()[g_sel_i].lat, mapdata::net_nodes()[g_sel_i].lon, 0, x, y);
    if (g_sel == S_PIN) return to_screen(g_pin_lat, g_pin_lon, 0, x, y);
    return false;
  };
  int sx, sy;
  if (g_card && sel_pos(sx, sy)) ring(layer, ox + sx, oy + sy, 11, ui::color::accent, 2, LV_OPA_COVER);
  if (!g_card && !g_menu && (int32_t)(g_reticle_until - sys::millis()) > 0) {
    Hit h = hit_test(MW / 2, MH / 2, 16);
    int cx = ox + MW / 2, cy = oy + MH / 2;
    if (h.kind != S_NONE) {
      SelKind k = g_sel;
      int ki = g_sel_i;
      g_sel = h.kind;
      g_sel_i = h.i;
      if (sel_pos(sx, sy)) ring(layer, ox + sx, oy + sy, 11, ui::color::accent, 2, LV_OPA_COVER);
      g_sel = k;
      g_sel_i = ki;
    } else {
      for (int s = -1; s <= 1; s += 2) {
        line(layer, cx + s * 4, cy, cx + s * 10, cy, ui::color::bg, 4, LV_OPA_60);
        line(layer, cx, cy + s * 4, cx, cy + s * 10, ui::color::bg, 4, LV_OPA_60);
        line(layer, cx + s * 4, cy, cx + s * 10, cy, ui::color::text, 2, LV_OPA_COVER);
        line(layer, cx, cy + s * 4, cx, cy + s * 10, ui::color::text, 2, LV_OPA_COVER);
      }
    }
  }

  // ---- scale bar and attribution, bottom left ----
  if (!g_card && !g_menu && (!g_empty || lv_obj_has_flag(g_empty, LV_OBJ_FLAG_HIDDEN))) {
    char lbl[16];
    int w = scale_bar(center_lat(), g_z, 72, lbl, sizeof lbl);
    int bx = ox + EDGE + 2, by = oy + MH - 26;
    line(layer, bx, by, bx + w, by, ui::color::bg, 5, LV_OPA_60);
    line(layer, bx, by, bx + w, by, ui::color::text, 2, LV_OPA_COVER);
    line(layer, bx, by - 4, bx, by, ui::color::text, 2, LV_OPA_COVER);
    line(layer, bx + w, by - 4, bx + w, by, ui::color::text, 2, LV_OPA_COVER);
    text(layer, bx + w + 6, by - 8, lbl, ui::color::text, ui::font_small, 60);
    text(layer, ox + EDGE, oy + MH - 16, "© OpenStreetMap · Protomaps", ui::color::text_faint, ui::font_small, 200);
  }
}

// ------------------------------------------------------------------ chrome
lv_obj_t* fab(lv_obj_t* parent, const char* sym, int x, int y, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, BTN, BTN);
  lv_obj_add_flag(b, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_style_radius(b, 10, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_90, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface2, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_border_color(b, ui::color::line, 0);
  lv_obj_set_ext_click_area(b, 4);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICK_FOCUSABLE);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, sym);
  lv_obj_set_style_text_color(l, ui::color::text, 0);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  return b;
}

void set_chip(const char* s, bool warn) {
  if (!g_chip) return;
  if (!s || !*s) { lv_obj_add_flag(g_chip, LV_OBJ_FLAG_HIDDEN); return; }
  lv_label_set_text(g_chip, s);
  lv_obj_set_style_text_color(g_chip, warn ? ui::color::warn : ui::color::text_dim, 0);
  lv_obj_remove_flag(g_chip, LV_OBJ_FLAG_HIDDEN);
}

uint32_t g_hint_until;

void refresh_chrome() {
  if (!g_map) return;
  // locate button: yellow while following my position
  lv_obj_set_style_text_color(lv_obj_get_child(g_locate, 0), g_follow ? ui::color::accent : ui::color::text, 0);
  // what is going on, in one line
  bool any_ready = false, any_wait = false;
  for (int i = 0; i < g_nvis; i++) {
    any_ready |= maptiles::pixels(g_vis[i].slot) != nullptr;
    maptiles::State st = maptiles::state(g_vis[i].slot);
    any_wait |= st == maptiles::State::Queued || st == maptiles::State::Loading || st == maptiles::State::Fetching;
  }
  bool nothing = g_tiles_ok && !any_ready && !any_wait;
  if (g_empty) {
    if (nothing && !g_menu && !g_card) {
      // the hint names the one thing that would bring the map here
      const char* h = (g_layers & L_ONLINE) && net::state() == net::State::Online ? "Rien en ligne à ce zoom : dézoomez."
                      : storage::mounted() ? "Téléchargez la zone, ou passez en Wi-Fi."
                                           : "Insérez une carte SD, ou passez en Wi-Fi.";
      lv_obj_t* eh = lv_obj_get_child(lv_obj_get_child(g_empty, 0), 1);
      if (strcmp(lv_label_get_text(eh), h) != 0) lv_label_set_text(eh, h);
      lv_obj_remove_flag(g_empty, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(g_empty, LV_OBJ_FLAG_HIDDEN);
  }
  if (g_legend) {
    // only over trail dots: elsewhere it would hide the map for nothing
    bool dots = false;
    if (g_layers & L_TRAIL) {
      ensure_projection();
      view_origin();
      int x, y;
      for (int i = 0; i < g_np_trail && !dots; i++) dots = to_screen(g_ptrail[i], 0, x, y);
    }
    bool show = dots && !g_card && !g_menu && lv_obj_has_flag(g_empty, LV_OBJ_FLAG_HIDDEN);
    if (show) lv_obj_remove_flag(g_legend, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(g_legend, LV_OBJ_FLAG_HIDDEN);
  }
  if (!g_tiles_ok) set_chip("Mémoire insuffisante pour la carte", true);
  else if ((int32_t)(g_hint_until - sys::millis()) > 0) set_chip("Boule : déplacer · clic : menu", false);
  else if (maptiles::fetching()) set_chip("Téléchargement de la zone…", false);
  else if (any_wait && !any_ready) set_chip("Chargement…", false);
  else if (!storage::mounted() && !nothing) set_chip("Pas de carte SD · aperçu en ligne", true);
  else if ((g_layers & L_LIVE) && maplive::count(sys::millis())) {
    char b[48];
    int n = maplive::count(sys::millis());
    snprintf(b, sizeof b, n > 1 ? "En direct · %d relais captés" : "En direct · %d relais capté", n);
    set_chip(b, false);
  }
  else set_chip(nullptr, false);
}

// ------------------------------------------------------------------ menu, card, layers
void close_menu();
void close_card();
void close_layers();
void open_layers();
void focus_map();

void quit() {
  g_quitting = true;
  ui::back();
}

void menu_cb(lv_event_t* e) {
  intptr_t what = (intptr_t)lv_event_get_user_data(e);
  close_menu();
  switch (what) {
    case 0: center_on_me(); break;
    case 1: zoom_to(g_z + 1); break;
    case 2: zoom_to(g_z - 1); break;
    case 3: open_layers(); break;
    case 4: mapapp::offline_open(); break;
    case 5: quit(); break;
    case 6: show_trail(); break;
  }
}

void open_menu() {
  if (g_menu || !g_root) return;
  lv_group_remove_all_objs(ui::group());
  g_menu = lv_obj_create(g_root);
  lv_obj_remove_style_all(g_menu);
  lv_obj_add_flag(g_menu, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_size(g_menu, 200, MH);
  lv_obj_set_pos(g_menu, MW - 200, 0);
  lv_obj_set_style_bg_opa(g_menu, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g_menu, ui::color::bg, 0);
  lv_obj_set_style_border_side(g_menu, LV_BORDER_SIDE_LEFT, 0);
  lv_obj_set_style_border_width(g_menu, 1, 0);
  lv_obj_set_style_border_color(g_menu, ui::color::line, 0);
  lv_obj_set_flex_flow(g_menu, LV_FLEX_FLOW_COLUMN);
  lv_obj_t* col = ui::column(g_menu);
  lv_obj_set_style_pad_row(col, 2, 0);
  struct { const char* icon; const char* label; int id; } items[] = {
    {LV_SYMBOL_GPS, "Me centrer", 0}, {ui::icon::ROUTE, "Voir la trace wardrive", 6}, {LV_SYMBOL_PLUS, "Zoom avant", 1},
    {LV_SYMBOL_MINUS, "Zoom arrière", 2}, {LV_SYMBOL_LIST, "Calques", 3}, {LV_SYMBOL_DOWNLOAD, "Cartes hors ligne", 4},
    {LV_SYMBOL_CLOSE, "Quitter la carte", 5},
  };
  bool trail = mapdata::trail_count() > 0;
  lv_obj_t* first = nullptr;
  for (auto& it : items) {
    if (it.id == 6 && !trail) continue;
    lv_obj_t* r = ui::row(col, it.icon, it.label, nullptr, nullptr, menu_cb, (void*)(intptr_t)it.id);
    lv_obj_set_style_min_height(r, trail ? 28 : 30, 0);   // seven rows still fit without scrolling
    lv_obj_set_style_pad_ver(r, 3, 0);
    if (!first) first = r;
  }
  ui::focus(first);
  refresh_chrome();
  invalidate();
}

void close_menu() {
  if (!g_menu) return;
  lv_obj_delete(g_menu);
  g_menu = nullptr;
  focus_map();
}

void card_action(lv_event_t*) {
  char arg[96] = "", hex[65];
  if (g_sel == S_CONTACT && g_sel_i < mapdata::contact_count()) {
    const mapdata::Contact& k = mapdata::contacts()[g_sel_i];
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", k.key[i]);
    if (k.type == mesh_api::TYPE_CHAT) { snprintf(arg, sizeof arg, "dm:%s", hex); ui::open("messages", arg); }
    else { snprintf(arg, sizeof arg, "key:%s", hex); ui::open("nodes", arg); }
  } else if (g_sel == S_NODE && g_sel_i < mapdata::net_count()) {
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", mapdata::net_nodes()[g_sel_i].key[i]);
    snprintf(arg, sizeof arg, "rep:%s", hex);
    ui::open("network", arg);
  }
}

void fmt_distance(char* out, size_t n, double m) {
  if (m < 1000) snprintf(out, n, "%d m", (int)(lround(m / 10) * 10));
  else if (m < 10000) snprintf(out, n, "%.1f km", m / 1000);
  else snprintf(out, n, "%d km", (int)lround(m / 1000));
  for (char* p = out; *p; p++) if (*p == '.') *p = ',';
}

// "à l'instant", "il y a 5 min"... ; empty when the time is unknown
void fmt_ago(char* out, size_t n, uint32_t then) {
  uint32_t now = mesh_api::now();
  if (!then || then > now + 60) { out[0] = 0; return; }
  uint32_t s = now > then ? now - then : 0;
  if (s < 120) snprintf(out, n, "à l’instant");
  else if (s < 3600) snprintf(out, n, "il y a %u min", (unsigned)(s / 60));
  else if (s < 86400 * 2) snprintf(out, n, "il y a %u h", (unsigned)(s / 3600));
  else snprintf(out, n, "il y a %u j", (unsigned)(s / 86400));
}

void open_card(SelKind kind, int i) {
  if (!g_root) return;
  if (g_card) { lv_obj_delete(g_card); g_card = nullptr; }
  g_sel = kind;
  g_sel_i = i;
  lv_group_remove_all_objs(ui::group());
  char title[40] = "", detail[96] = "", dist[16] = "";
  const char* action = nullptr;
  double lat = 0, lon = 0;
  lv_color_t dot = ui::color::info;
  bool has_dot = false;
  if (kind == S_CONTACT) {
    const mapdata::Contact& k = mapdata::contacts()[i];
    snprintf(title, sizeof title, "%s", k.name);
    lat = k.lat; lon = k.lon;
    const char* type = k.type == mesh_api::TYPE_CHAT ? "Contact" : k.type == mesh_api::TYPE_REPEATER ? "Répéteur"
                     : k.type == mesh_api::TYPE_ROOM ? "Salon" : "Capteur";
    char ago[40];
    fmt_ago(ago, sizeof ago, k.last_heard);
    if (!ago[0]) snprintf(detail, sizeof detail, k.type == mesh_api::TYPE_CHAT ? "Jamais entendu" : "%s", type);
    else if (k.type == mesh_api::TYPE_CHAT) snprintf(detail, sizeof detail, "Entendu %s", ago);
    else snprintf(detail, sizeof detail, "%s · entendu %s", type, ago);
    action = k.type == mesh_api::TYPE_CHAT ? "Écrire" : "Détails";
    has_dot = true;
  } else if (kind == S_NODE) {
    const Node& n = mapdata::net_nodes()[i];
    snprintf(title, sizeof title, "%s", n.name);
    lat = n.lat; lon = n.lon;
    static const char* st[] = {"En ligne", "Incertain", "Hors ligne", "Inactif"};
    snprintf(detail, sizeof detail, "%s · %s", st[n.status & 3], n.room ? "salon" : "répéteur");
    dot = status_color(n.status);
    has_dot = true;
    action = "Fiche";
    // a repeater I also know through the mesh: open its page in Nœuds
    for (int j = 0; j < mapdata::contact_count(); j++)
      if (key_matches(mapdata::contacts()[j].key, n.key)) { g_sel = S_CONTACT; g_sel_i = j; action = "Détails"; break; }
  } else {
    snprintf(title, sizeof title, "Point indiqué");
    lat = g_pin_lat; lon = g_pin_lon;
    snprintf(detail, sizeof detail, "%.5f, %.5f", lat, lon);
  }
  gps::Fix f = gps::fix();
  if (f.valid) {
    fmt_distance(dist, sizeof dist, distance_m(f.lat, f.lon, lat, lon));
    size_t l = strlen(detail);
    snprintf(detail + l, sizeof detail - l, " · %s", dist);
  }

  g_card = ui::card(g_root);
  lv_obj_add_flag(g_card, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_size(g_card, MW - 2 * EDGE - BTN - EDGE, LV_SIZE_CONTENT);
  lv_obj_align(g_card, LV_ALIGN_BOTTOM_LEFT, EDGE, -EDGE);
  lv_obj_set_flex_flow(g_card, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g_card, 8, 0);
  lv_obj_t* txt = lv_obj_create(g_card);
  lv_obj_remove_style_all(txt);
  lv_obj_set_flex_grow(txt, 1);
  lv_obj_set_height(txt, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(txt, 2, 0);
  // title row: a dot in the marker's colour ties the card to what is highlighted on the map
  lv_obj_t* tr = lv_obj_create(txt);
  lv_obj_remove_style_all(tr);
  lv_obj_set_size(tr, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(tr, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(tr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(tr, 6, 0);
  if (has_dot) {
    lv_obj_t* d0 = lv_obj_create(tr);
    lv_obj_remove_style_all(d0);
    lv_obj_set_size(d0, 8, 8);
    lv_obj_set_style_radius(d0, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d0, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(d0, dot, 0);
  }
  lv_obj_t* t = lv_label_create(tr);
  lv_label_set_text(t, title);
  lv_obj_set_flex_grow(t, 1);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_t* d = lv_label_create(txt);
  lv_label_set_text(d, detail);
  lv_obj_set_width(d, lv_pct(100));
  lv_label_set_long_mode(d, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_font(d, ui::font_small, 0);
  lv_obj_set_style_text_color(d, ui::color::text_dim, 0);
  if (action) {
    lv_obj_t* b = ui::button(g_card, action, true, card_action, nullptr);
    lv_obj_set_height(b, 30);
    ui::focus(b);
  }
  refresh_chrome();
  invalidate();
}

void close_card() {
  if (!g_card) return;
  lv_obj_delete(g_card);
  g_card = nullptr;
  g_sel = S_NONE;
  focus_map();
}

void layer_cb(lv_event_t* e) {
  uint32_t bit = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
  if (lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED)) g_layers |= bit;
  else g_layers &= ~bit;
  maptiles::set_online(g_layers & L_ONLINE);
  if (bit == L_NETWORK && (g_layers & L_NETWORK)) mapdata::net_refresh();
  settings::set_int("map_layers", (int32_t)g_layers);
  invalidate();
}

void open_layers() {
  g_layers_panel = mapapp::panel_open();
  ui::header(g_layers_panel, "Calques");
  lv_obj_t* col = ui::column(g_layers_panel);
  ui::toggle(col, "Mes contacts", g_layers & L_CONTACTS, layer_cb, (void*)(uintptr_t)L_CONTACTS);
  ui::toggle(col, "Répéteurs bemeshlink.app", g_layers & L_NETWORK, layer_cb, (void*)(uintptr_t)L_NETWORK);
  ui::toggle(col, "Relais captés en direct", g_layers & L_LIVE, layer_cb, (void*)(uintptr_t)L_LIVE);
  ui::toggle(col, "Trace wardrive", g_layers & L_TRAIL, layer_cb, (void*)(uintptr_t)L_TRAIL);
  ui::toggle(col, "Compléter la carte en Wi-Fi", g_layers & L_ONLINE, layer_cb, (void*)(uintptr_t)L_ONLINE);
  // where the repeater list comes from
  char info[96];
  if (mapdata::net_loading()) snprintf(info, sizeof info, "Mise à jour des répéteurs…");
  else if (mapdata::net_count()) {
    char ago[40];
    fmt_ago(ago, sizeof ago, mapdata::net_fetched_at());
    snprintf(info, sizeof info, "%d répéteurs, liste mise à jour %s.", mapdata::net_count(), ago);
  } else if (net::state() != net::State::Online) snprintf(info, sizeof info, "Connectez le Wi-Fi pour afficher les répéteurs.");
  else snprintf(info, sizeof info, "Liste des répéteurs indisponible.");
  lv_obj_t* l = lv_label_create(col);
  lv_label_set_text(l, info);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(l, ui::font_small, 0);
  lv_obj_set_style_text_color(l, ui::color::text_faint, 0);
  lv_obj_set_style_pad_hor(l, 4, 0);
}

void close_layers() {
  if (!g_layers_panel) return;
  mapapp::panel_close(g_layers_panel);
  g_layers_panel = nullptr;
}

// ------------------------------------------------------------------ input
void show_reticle() { g_reticle_until = sys::millis() + 4000; }

void key_pan(int dx, int dy) {
  uint32_t now = sys::millis();
  g_pan_streak = now - g_last_pan < 200 ? (g_pan_streak < 4 ? g_pan_streak + 1 : 4) : 0;
  g_last_pan = now;
  int step = 40 + 14 * g_pan_streak;   // the trackball speeds up when rolled fast
  show_reticle();
  pan(dx * step, dy * step);
}

void click_select() {
  Hit h = hit_test(MW / 2, MH / 2, 16);
  if (h.kind != S_NONE) open_card(h.kind, h.i);
  else open_menu();
}

void map_event(lv_event_t* e) {
  lv_event_code_t code = lv_event_get_code(e);
  lv_indev_t* in = lv_indev_active();
  if (code == LV_EVENT_KEY) {
    uint32_t k = lv_event_get_key(e);
    switch (k) {
      case LV_KEY_RIGHT: key_pan(1, 0); break;
      case LV_KEY_LEFT: key_pan(-1, 0); break;
      case LV_KEY_UP: key_pan(0, -1); break;
      case LV_KEY_DOWN: key_pan(0, 1); break;
      case '+': case '=': case 'i': case 'I': zoom_to(g_z + 1); break;
      case '-': case 'o': case 'O': zoom_to(g_z - 1); break;
      case 'c': case 'C': center_on_me(); break;
      case 'w': case 'W': show_trail(); break;
      case 'm': case 'M': open_menu(); break;
      case 'q': case 'Q': case LV_KEY_BACKSPACE: quit(); break;
      default: break;
    }
  } else if (code == LV_EVENT_PRESSED && in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) {
    lv_indev_get_point(in, &g_press_at);
    g_dragged = false;
  } else if (code == LV_EVENT_PRESSING && in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) {
    lv_point_t v;
    lv_indev_get_vect(in, &v);
    lv_point_t p;
    lv_indev_get_point(in, &p);
    if (abs(p.x - g_press_at.x) + abs(p.y - g_press_at.y) > 8) g_dragged = true;
    if (g_dragged && (v.x || v.y)) pan(-v.x, -v.y);
  } else if (code == LV_EVENT_CLICKED) {
    if (in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) {
      if (g_dragged) return;
      if (g_menu) { close_menu(); return; }
      lv_area_t c;
      lv_obj_get_coords(g_map, &c);
      Hit h = hit_test(g_press_at.x - c.x1, g_press_at.y - c.y1, 18);
      if (h.kind != S_NONE) open_card(h.kind, h.i);
      else if (g_card) close_card();
    } else {
      click_select();
    }
  }
}

void sentinel_focused(lv_event_t* e) {
  // the trackball rolled up or down past the map: pan, and keep the focus on the map
  bool down = lv_event_get_target(e) == g_sent_next;
  lv_group_focus_obj(g_map);
  key_pan(0, down ? 1 : -1);
}

void focus_map() {
  if (!g_map) return;
  lv_group_t* g = ui::group();
  lv_group_remove_all_objs(g);
  // order map, below, above: "next" lands below the map, "prev" wraps to above it
  lv_group_add_obj(g, g_map);
  lv_group_add_obj(g, g_sent_next);
  lv_group_add_obj(g, g_sent_prev);
  lv_group_focus_obj(g_map);
  refresh_chrome();
  invalidate();
}

lv_obj_t* sentinel(lv_obj_t* parent) {
  lv_obj_t* s = lv_obj_create(parent);
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, 1, 1);
  lv_obj_add_flag(s, LV_OBJ_FLAG_FLOATING);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(s, sentinel_focused, LV_EVENT_FOCUSED, nullptr);
  return s;
}

// ------------------------------------------------------------------ lifecycle
#ifdef BML_SIM
// BML_MAP_TRAIL=1: a wardrive session running in Brussels. The SD card's sample drive goes into the
// flash trail file, two thirds at once and a row per call after that (every 3 s). The session pauses
// for 15 minutes after row 60 (the line breaks there) and nobody hears rows 30 to 41.
void sim_trail_step() {
  static char* src;
  static uint32_t len, pos;
  static int row;
  if (!getenv("BML_MAP_TRAIL")) return;
  if (!src) {
    int64_t n = storage::size("/wardrive/trail.csv");
    if (n <= 0 || !(src = (char*)malloc(n + 1)) || !storage::read_at("/wardrive/trail.csv", 0, src, n, len)) return;
    src[len] = 0;
    pos = strchr(src, '\n') + 1 - src;   // past the header
    const char* h = "ts,lat,lon,heard_count,best_snr\n";
    sys::file_write("/wardrive/trail.csv", h, strlen(h));
  }
  for (int burst = row ? 1 : 100; burst > 0 && pos < len; burst--, row++) {
    char* nl = strchr(src + pos, '\n');
    if (!nl) break;
    *nl = 0;
    unsigned ts;
    double lat, lon, snr;
    int heard, got = sscanf(src + pos, "%u,%lf,%lf,%d,%lf", &ts, &lat, &lon, &heard, &snr);
    pos = nl + 1 - src;
    if (got < 4) continue;
    if (row >= 30 && row < 42) heard = 0;
    char line[96], snrs[16] = "";
    if (heard && got == 5) snprintf(snrs, sizeof snrs, "%.2f", snr);
    int n = snprintf(line, sizeof line, "%u,%.6f,%.6f,%d,%s\n", ts + (row > 60 ? 900 : 0), lat, lon, heard, snrs);
    sys::file_append("/wardrive/trail.csv", line, n);
  }
}
#endif

void tick(lv_timer_t*) {
  if (!g_map) return;
  maptiles::set_online((g_layers & L_ONLINE) && net::state() == net::State::Online);
  bool redraw = maptiles::pump(6);
  if (g_contacts_dirty) { g_contacts_dirty = false; mapdata::refresh_contacts(); g_proj_dirty = true; }
  if (g_layers & L_NETWORK) mapdata::net_refresh();
  if (mapdata::take_dirty()) { g_proj_dirty = true; redraw = true; }
  static uint32_t last_gps, last_live, live_seen, pulse_until;
  static double seen_lat, seen_lon;
  static bool seen_valid;
  uint32_t now = sys::millis();
  if (now - last_gps > 1000) {   // my marker moves, the view follows when asked to
    last_gps = now;
    gps::Fix f = gps::fix();
    if (g_follow && f.valid) {
      double x = lon_to_x(f.lon, g_z), y = lat_to_y(f.lat, g_z);
      if (fabs(x - g_cx) > 2 || fabs(y - g_cy) > 2) { g_cx = x; g_cy = y; update_tiles(); redraw = true; }
    }
    // a full redraw costs over 100 ms: only when the fix actually changed (about a metre)
    if (f.valid != seen_valid || fabs(f.lat - seen_lat) > 1e-5 || fabs(f.lon - seen_lon) > 1e-5) {
      seen_valid = f.valid; seen_lat = f.lat; seen_lon = f.lon;
      g_live_version = ~0u;   // "nearest to me" may change
      redraw = true;
    }
    refresh_chrome();
  }
#ifdef BML_SIM
  // BML_MAP_LIVE=1: three repeaters of the fixture were just heard, at three signal levels
  static bool sim_live;
  if (getenv("BML_MAP_LIVE") && !sim_live && mapdata::net_count() >= 3) {
    sim_live = true;
    const float snr[] = {7, -4, -13};
    for (int i = 0; i < 3; i++) {
      const uint8_t f[] = {0x15, 0x01, mapdata::net_nodes()[i * 2].key[0], 0x00};
      maplive::note(f, sizeof f, snr[i], now - i * 90000u - 600);
    }
  }
#endif
  if (g_layers & L_LIVE) {
    // a frame just arrived: animate its pulse for 1.5 s (a frame every 150 ms), then one last redraw;
    // every 20 s the lines fade a little
    if (maplive::version() != live_seen) { live_seen = maplive::version(); pulse_until = now + 1650; }
    bool pulsing = (int32_t)(pulse_until - now) > 0;
    if (now - last_live > (pulsing ? 150u : 20000u)) { last_live = now; redraw = true; }
  }
  // a running wardrive session appends a row per ping: one stat every 3 s, a reload when it grew
  static uint32_t last_trail;
  if (now - last_trail > 3000) {
    last_trail = now;
#ifdef BML_SIM
    sim_trail_step();
#endif
    if ((g_layers & L_TRAIL) && mapdata::trail_changed()) { mapdata::trail_load(); redraw = true; }
  }
  static bool reticle_was;
  bool reticle = (int32_t)(g_reticle_until - now) > 0;
  if (reticle != reticle_was) { reticle_was = reticle; redraw = true; }
  if (redraw) { update_tiles(); invalidate(); refresh_chrome(); }
  if (mapapp::offline_is_open()) mapapp::offline_tick();
}

void on_mesh(const mesh_api::Event& ev, void*) {
  if (ev.type == mesh_api::EV_CONTACT) g_contacts_dirty = true;   // positions come with adverts
  if (ev.type == mesh_api::EV_RX_RAW) maplive::note(ev.raw, ev.raw_len, ev.snr, sys::millis());   // map open or not
}

void boot() {
  storage::begin();
  mesh_api::subscribe(on_mesh, nullptr);
  maptiles::dl_boot();
}

void bg_loop() { maptiles::dl_loop(); }

const char* open_arg() {
  const char* arg = ui::open_arg();
#ifdef BML_SIM
  // the simulator's "open:" step takes no argument: BML_MAP_ARG=at:lat,lon or wardrive stands in for it
  if (!*arg && getenv("BML_MAP_ARG")) arg = getenv("BML_MAP_ARG");
#endif
  return arg;
}

void initial_view() {
  const char* arg = open_arg();
  double lat, lon;
  g_has_pin = false;
  if (!strncmp(arg, "at:", 3) && sscanf(arg + 3, "%lf,%lf", &lat, &lon) == 2 && fabs(lat) <= 85 && fabs(lon) <= 180) {
    g_has_pin = true;
    g_pin_lat = lat;
    g_pin_lon = lon;
    g_z = 16;
    g_follow = false;
    set_center(lat, lon);
    return;
  }
  gps::Fix f = gps::fix();
  if (f.valid) {
    g_z = settings::get_int("map_z", 15);
    g_follow = true;
    set_center(f.lat, f.lon);
    return;
  }
  int32_t la = settings::get_int("map_lat", 0), lo = settings::get_int("map_lon", 0);
  g_follow = false;
  if (la || lo) {
    g_z = settings::get_int("map_z", 13);
    set_center(la / 1e6, lo / 1e6);
    return;
  }
  mesh_api::SelfInfo s = mesh_api::self();
  g_z = 12;
  if (s.lat != 0 || s.lon != 0) set_center(s.lat, s.lon);
  else set_center(50.8466, 4.3528);   // Brussels
}

void empty_cb(lv_event_t*) { mapapp::offline_open(); }

void create(lv_obj_t* root) {
  g_root = root;
  g_quitting = false;
  g_reticle_until = 0;
  g_sel = S_NONE;
  g_layers = (uint32_t)settings::get_int("map_layers", (int32_t)g_layers);
  if (!settings::get_int("map_live_set", 0)) {   // layers saved before the live layer existed
    g_layers |= L_LIVE;
    settings::set_int("map_live_set", 1);
  }
  if (g_z < MIN_Z || g_z > MAX_Z) g_z = 15;
  initial_view();
  if (g_z < MIN_Z || g_z > MAX_Z) { g_z = 15; set_center(50.8466, 4.3528); }
  if (!storage::mounted()) storage::begin();   // a card inserted since boot
  g_tiles_ok = maptiles::begin();
  for (auto& d : g_dsc) {
    memset(&d, 0, sizeof d);
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_RGB565;
    d.header.w = TILE;
    d.header.h = TILE;
    d.header.stride = TILE * 2;
    d.data_size = TILE * TILE * 2;
  }
  mapdata::refresh_contacts();
  mapdata::net_load_cache();
#ifdef BML_SIM
  sim_trail_step();
#endif
  mapdata::trail_load();

  g_map = lv_obj_create(root);
  lv_obj_remove_style_all(g_map);
  lv_obj_set_size(g_map, MW, MH);
  lv_obj_add_flag(g_map, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(g_map, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(g_map, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(g_map, draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(g_map, map_event, LV_EVENT_ALL, nullptr);
  g_sent_prev = sentinel(root);
  g_sent_next = sentinel(root);

  // empty state: a card at the bottom, like a marker's, so the place itself stays visible
  g_empty = ui::card(root);
  lv_obj_add_flag(g_empty, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_size(g_empty, MW - 2 * EDGE - BTN - EDGE, LV_SIZE_CONTENT);
  lv_obj_align(g_empty, LV_ALIGN_BOTTOM_LEFT, EDGE, -EDGE);
  lv_obj_set_flex_flow(g_empty, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_empty, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g_empty, 8, 0);
  lv_obj_t* etx = lv_obj_create(g_empty);
  lv_obj_remove_style_all(etx);
  lv_obj_set_flex_grow(etx, 1);
  lv_obj_set_height(etx, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(etx, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(etx, 2, 0);
  lv_obj_t* et = lv_label_create(etx);
  lv_label_set_text(et, "Pas de carte ici");
  lv_obj_t* eh = lv_label_create(etx);
  lv_label_set_text(eh, "");
  lv_obj_set_width(eh, lv_pct(100));
  lv_label_set_long_mode(eh, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(eh, ui::font_small, 0);
  lv_obj_set_style_text_color(eh, ui::color::text_dim, 0);
  lv_obj_t* eb = lv_button_create(g_empty);   // touch; the trackball reaches it through the menu
  lv_obj_remove_style_all(eb);
  lv_obj_set_height(eb, 30);
  lv_obj_set_style_pad_hor(eb, 12, 0);
  lv_obj_set_style_radius(eb, 8, 0);
  lv_obj_set_style_bg_opa(eb, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(eb, ui::color::accent, 0);
  lv_obj_remove_flag(eb, LV_OBJ_FLAG_CLICK_FOCUSABLE);
  lv_obj_t* ebl = lv_label_create(eb);
  lv_label_set_text(ebl, "Cartes");
  lv_obj_set_style_text_color(ebl, ui::color::on_accent, 0);
  lv_obj_center(ebl);
  lv_obj_add_event_cb(eb, empty_cb, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_flag(g_empty, LV_OBJ_FLAG_HIDDEN);

  // floating controls (touch); the menu offers the same to the trackball
  fab(root, LV_SYMBOL_LEFT, EDGE, EDGE, [](lv_event_t*) { quit(); });
  fab(root, LV_SYMBOL_BARS, MW - EDGE - BTN, EDGE, [](lv_event_t*) { if (g_menu) close_menu(); else open_menu(); });
  lv_obj_t* zoom = lv_obj_create(root);
  lv_obj_remove_style_all(zoom);
  lv_obj_add_flag(zoom, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_size(zoom, BTN, BTN * 2 + 1);
  lv_obj_set_pos(zoom, MW - EDGE - BTN, MH - EDGE - BTN - EDGE - (BTN * 2 + 1));
  lv_obj_set_style_radius(zoom, 10, 0);
  lv_obj_set_style_clip_corner(zoom, true, 0);
  lv_obj_set_style_bg_opa(zoom, LV_OPA_90, 0);
  lv_obj_set_style_bg_color(zoom, ui::color::surface, 0);
  lv_obj_set_style_border_width(zoom, 1, 0);
  lv_obj_set_style_border_color(zoom, ui::color::line, 0);
  lv_obj_set_flex_flow(zoom, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(zoom, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < 2; i++) {
    if (i) {
      lv_obj_t* hair = lv_obj_create(zoom);
      lv_obj_remove_style_all(hair);
      lv_obj_set_size(hair, lv_pct(100), 1);
      lv_obj_set_style_bg_opa(hair, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(hair, ui::color::line, 0);
    }
    lv_obj_t* b = lv_button_create(zoom);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, lv_pct(100), BTN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, ui::color::surface2, LV_STATE_PRESSED);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, i ? LV_SYMBOL_MINUS : LV_SYMBOL_PLUS);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, [](lv_event_t* e) { zoom_to(g_z + (lv_event_get_user_data(e) ? -1 : 1)); }, LV_EVENT_CLICKED,
                        (void*)(intptr_t)i);
  }
  g_locate = fab(root, LV_SYMBOL_GPS, MW - EDGE - BTN, MH - EDGE - BTN, [](lv_event_t*) { center_on_me(); });

  g_chip = lv_label_create(root);
  lv_obj_add_flag(g_chip, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_style_text_font(g_chip, ui::font_small, 0);
  lv_obj_set_style_bg_opa(g_chip, LV_OPA_90, 0);
  lv_obj_set_style_bg_color(g_chip, ui::color::surface, 0);
  lv_obj_set_style_radius(g_chip, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(g_chip, 10, 0);
  lv_obj_set_style_pad_ver(g_chip, 4, 0);
  lv_obj_set_style_max_width(g_chip, MW - 2 * (EDGE + BTN + EDGE), 0);
  lv_obj_align(g_chip, LV_ALIGN_TOP_MID, 0, EDGE + 7);
  lv_obj_add_flag(g_chip, LV_OBJ_FLAG_HIDDEN);

  // trail legend, bottom left above the scale bar: three greens (weak to strong), then red
  g_legend = lv_obj_create(root);
  lv_obj_remove_style_all(g_legend);
  lv_obj_add_flag(g_legend, LV_OBJ_FLAG_FLOATING);
  lv_obj_remove_flag(g_legend, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(g_legend, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(g_legend, LV_OPA_90, 0);
  lv_obj_set_style_bg_color(g_legend, ui::color::surface, 0);
  lv_obj_set_style_radius(g_legend, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(g_legend, 10, 0);
  lv_obj_set_style_pad_ver(g_legend, 4, 0);
  lv_obj_set_style_pad_column(g_legend, 3, 0);
  lv_obj_set_flex_flow(g_legend, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_legend, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  for (int l : {1, 2, 3, -1, 0, -2}) {
    if (l < 0) {
      lv_obj_t* k = lv_label_create(g_legend);
      lv_label_set_text(k, l == -1 ? "Entendu" : "Personne");
      lv_obj_set_style_text_font(k, ui::font_small, 0);
      lv_obj_set_style_text_color(k, ui::color::text_dim, 0);
      lv_obj_set_style_margin_right(k, l == -1 ? 8 : 0, 0);
      continue;
    }
    lv_obj_t* dot = lv_obj_create(g_legend);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 8, 8);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dot, trail_color(l), 0);
  }
  lv_obj_align(g_legend, LV_ALIGN_BOTTOM_LEFT, EDGE, -40);
  lv_obj_add_flag(g_legend, LV_OBJ_FLAG_HIDDEN);

  int shown = settings::get_int("map_hint", 0);
  if (shown < 3) {
    settings::set_int("map_hint", shown + 1);
    g_hint_until = sys::millis() + 3500;
  }
  maptiles::set_online((g_layers & L_ONLINE) && net::state() == net::State::Online);
  if (!strcmp(open_arg(), "wardrive")) show_trail();
  focus_map();
  update_tiles();
  g_timer = lv_timer_create(tick, 50, nullptr);
  refresh_chrome();
}

void free_snapshot(lv_event_t* e) { lv_draw_buf_destroy((lv_draw_buf_t*)lv_event_get_user_data(e)); }

void destroy() {
  if (mapapp::offline_is_open()) mapapp::offline_close();
  if (g_timer) lv_timer_delete(g_timer);
  g_timer = nullptr;
  save_view();
  // The old screen keeps drawing while it slides out, but the tile memory goes now: freeze the map
  // into a picture for those 160 ms (or leave it blank if memory is short).
  if (g_map) {
    lv_draw_buf_t* snap = g_tiles_ok ? lv_snapshot_take(g_map, LV_COLOR_FORMAT_RGB565) : nullptr;
    lv_obj_remove_event_cb(g_map, draw_cb);
    lv_obj_remove_event_cb(g_map, map_event);   // it reads g_map, null from here on
    free_projection();
    if (snap) {
      lv_obj_t* img = lv_image_create(g_map);
      lv_image_set_src(img, snap);
      lv_obj_add_event_cb(img, free_snapshot, LV_EVENT_DELETE, snap);
    }
  }
  g_root = g_map = g_sent_prev = g_sent_next = g_chip = g_locate = g_menu = g_card = g_layers_panel = g_empty = g_legend = nullptr;
  g_sel = S_NONE;
  g_nvis = 0;
  maptiles::end();
  mapdata::trail_free();
}

bool on_back() {
  if (g_quitting) return false;
  if (mapapp::offline_is_open()) {
    if (!mapapp::offline_back()) mapapp::offline_close();
    return true;
  }
  if (g_layers_panel) { close_layers(); return true; }
  if (g_menu) { close_menu(); return true; }
  if (g_card) { close_card(); return true; }
  key_pan(-1, 0);   // the trackball's left: pan, like the other directions (quit from the menu)
  return true;
}
}  // namespace

// ------------------------------------------------------------------ shared with map_offline.cpp
namespace mapapp {
lv_obj_t* panel_open() {
  lv_group_remove_all_objs(ui::group());
  lv_obj_t* p = lv_obj_create(g_root);
  lv_obj_remove_style_all(p);
  lv_obj_add_flag(p, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_size(p, MW, MH);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(p, ui::color::bg, 0);
  lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
  return p;
}
void panel_close(lv_obj_t* p) {
  if (p) lv_obj_delete(p);
  focus_map();
}
void center_on(double lat, double lon, int z) {
  g_z = z;
  g_follow = false;
  set_center(lat, lon);
  moved();
}
}  // namespace mapapp

namespace maptiles {
void on_progress(const Progress& p) {
  char s[24];
  if (!p.active) ui::set_activity("map", nullptr);
  else if (p.paused) ui::set_activity("map", nullptr);
  else {
    snprintf(s, sizeof s, LV_SYMBOL_DOWNLOAD " %u %%", p.total ? (unsigned)(p.done * 100 / p.total) : 0);
    ui::set_activity("map", s);
  }
}
}  // namespace maptiles

App app_map = {"map", "Carte", LV_SYMBOL_IMAGE, 0, create, destroy, on_back, boot, bg_loop, false};
