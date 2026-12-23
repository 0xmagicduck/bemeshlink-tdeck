// Nœuds: contacts and nodes of the mesh. App shell, list, and the small widgets the views share.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "nodes_ui.h"
#include "nodes_mesh.h"
#include "core/gps.h"
#include "core/settings.h"
#include "core/sys.h"

using mesh_api::Contact;

namespace nodes {

lv_obj_t* g_root;
View g_view;
uint8_t g_key[32];

static bool g_direct;             // opened on a contact by another app: back leaves the app
static Filter g_filter = F_ALL;
static Sort g_sort = S_RECENT;
static char g_query[24];
static Contact* g_all;            // snapshot of the contacts while the list is open (PSRAM)
static uint16_t* g_sel;
static int g_n, g_nsel, g_start, g_cap;   // g_start: first row of the page on screen
static bool g_dirty;              // the contact set changed: rebuild the list in place
static uint8_t g_focus_key[32];   // row to focus when the list is rebuilt
static bool g_has_focus_key;
static lv_obj_t* g_list;
enum Refocus : uint8_t { RF_ROW, RF_FILTER, RF_SORT };
static Refocus g_refocus;          // which control keeps focus when it rebuilds the list
static constexpr int PAGE = 30;
static constexpr int ROW_H = 40;

// New-contact toasts are grouped so a burst of adverts gives one toast.
static int g_new_count;
static char g_new_name[32];
static uint8_t g_new_type;
static uint32_t g_new_at;
static bool g_new_unstored;

// ---- discovered but not stored ----
static Contact* g_found;          // newest last (PSRAM)
static int g_nfound;
static bool g_full_told;

static void found_remove(int i) {
  memmove(g_found + i, g_found + i + 1, sizeof(Contact) * (--g_nfound - i));
}
int found_count() {   // forgets the ones stored since (a later advert, a link, the phone)
  Contact c;
  for (int i = g_nfound - 1; i >= 0; i--) if (nodes_mesh::contact_find(g_found[i].pub_key, 32, c)) found_remove(i);
  return g_nfound;
}
const Contact& found_at(int i) { return g_found[i]; }
void found_add(const uint8_t* key) {
  int i = 0;
  while (i < g_nfound && memcmp(g_found[i].pub_key, key, 32)) i++;
  if (i == g_nfound) { ui::toast("Ce nœud n’est plus dans la liste", ui::Toast::Warn); return; }
  if (!mesh_api::contact_add(g_found[i])) { ui::toast("Carnet plein : supprimez un nœud d’abord", ui::Toast::Error); return; }
  char t[64];
  snprintf(t, sizeof t, "%s ajouté", g_found[i].name);
  ui::toast(t, ui::Toast::Ok);
  found_remove(i);
}
// True when this node was not in the ring yet.
static bool found_note(const Contact& c) {
  if (!g_found) g_found = (Contact*)malloc(sizeof(Contact) * FOUND_MAX);
  if (!g_found) return false;
  for (int i = 0; i < g_nfound; i++) if (!memcmp(g_found[i].pub_key, c.pub_key, 32)) { g_found[i] = c; return false; }
  if (g_nfound == FOUND_MAX) found_remove(0);
  g_found[g_nfound++] = c;
  return true;
}

// ---------------------------------------------------------------- widgets
lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t col) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, col, 0);
  ui::paint_label(l, LV_OPA_COVER);   // black on a focused (yellow) row
  return l;
}

static lv_obj_t* stack(lv_obj_t* parent, lv_flex_flow_t flow, int gap) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(o, flow);
  lv_obj_set_style_pad_gap(o, gap, 0);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  // Children's focus rings sit outside them: let them draw past the stack's edges.
  lv_obj_add_flag(o, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_add_event_cb(o, [](lv_event_t* e) { lv_event_set_ext_draw_size(e, 5); }, LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
  lv_obj_refresh_ext_draw_size(o);
  return o;
}
lv_obj_t* hstack(lv_obj_t* parent, int gap) {
  lv_obj_t* o = stack(parent, LV_FLEX_FLOW_ROW, gap);
  lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return o;
}
lv_obj_t* vstack(lv_obj_t* parent, int gap) { return stack(parent, LV_FLEX_FLOW_COLUMN, gap); }

void kfocus(lv_obj_t* o) {
  ui::focus(o);
  lv_obj_add_state(o, LV_STATE_FOCUS_KEY);   // programmatic focus shows the trackball ring too
}

void focus_ring(lv_obj_t* o) {
  lv_obj_add_flag(o, LV_OBJ_FLAG_USER_1);   // build() turns it into a solid focus once its children exist
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(o, ui::color::surface2, LV_STATE_PRESSED);
}

lv_obj_t* avatar_text(lv_obj_t* parent, const char* text, int size, lv_color_t bg, lv_color_t fg, const lv_font_t* font) {
  lv_obj_t* a = lv_label_create(parent);
  lv_label_set_text(a, text);
  lv_obj_set_size(a, size, size);
  lv_obj_set_style_radius(a, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(a, bg, 0);
  lv_obj_set_style_text_color(a, fg, 0);
  lv_obj_set_style_text_font(a, font, 0);
  lv_obj_set_style_text_align(a, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(a, (size - lv_font_get_line_height(font)) / 2, 0);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  return a;
}

lv_obj_t* avatar(lv_obj_t* parent, const Contact& c, int size) {
  const lv_font_t* f = size >= 36 ? ui::font_title : ui::font_body;
  lv_obj_t* a;
  switch (c.type) {
    case mesh_api::TYPE_REPEATER: a = avatar_text(parent, LV_SYMBOL_WIFI, size, ui::color::surface2, ui::color::info, f); break;
    case mesh_api::TYPE_ROOM: a = avatar_text(parent, LV_SYMBOL_HOME, size, ui::color::surface2, ui::color::ok, f); break;
    case mesh_api::TYPE_SENSOR: a = avatar_text(parent, LV_SYMBOL_EYE_OPEN, size, ui::color::surface2, ui::color::warn, f); break;
    default: {
      char ini[12];
      initials(c.name, ini, sizeof ini);
      a = avatar_text(parent, ini, size, ui::color::surface2, ui::color::text, size >= 36 ? ui::font_title : ui::font_small);
    }
  }
  if (c.favourite) {   // favourites wear an accent ring
    lv_obj_set_style_border_width(a, 2, 0);
    lv_obj_set_style_border_color(a, ui::color::accent, 0);
    lv_obj_set_style_border_color(a, ui::color::on_accent, LV_STATE_USER_1);
    lv_obj_set_style_pad_top(a, lv_obj_get_style_pad_top(a, 0) - 2, 0);
  }
  return a;
}

static void arrow_draw(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  float cx = (a.x1 + a.x2 + 1) / 2.f, cy = (a.y1 + a.y2 + 1) / 2.f;
  float r = (lv_area_get_width(&a) - 1) / 2.f;
  float t = (float)((intptr_t)lv_obj_get_user_data(o)) * (float)M_PI / 180.f;
  auto pt = [&](float ang, float rad) {
    lv_point_precise_t p;
    p.x = cx + sinf(t + ang) * rad;
    p.y = cy - cosf(t + ang) * rad;
    return p;
  };
  lv_point_precise_t tip = pt(0, r), left = pt(2.5f, r), right = pt(-2.5f, r), notch = pt((float)M_PI, r * 0.35f);
  lv_draw_triangle_dsc_t d;
  lv_draw_triangle_dsc_init(&d);
  d.bg_color = lv_obj_get_style_text_color(o, 0);
  d.bg_opa = LV_OPA_COVER;
  d.p[0] = tip; d.p[1] = left; d.p[2] = notch;
  lv_draw_triangle(layer, &d);
  d.p[0] = tip; d.p[1] = notch; d.p[2] = right;
  lv_draw_triangle(layer, &d);
}

lv_obj_t* arrow(lv_obj_t* parent, int size, double bearing, lv_color_t col) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, size, size);
  lv_obj_set_style_text_color(o, col, 0);
  lv_obj_set_user_data(o, (void*)(intptr_t)lround(bearing));
  ui::paint_label(o, LV_OPA_COVER);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(o, arrow_draw, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

lv_obj_t* busy(lv_obj_t* parent, const char* title, const char* hint) {
  lv_obj_t* box = vstack(parent, 6);
  lv_obj_set_width(box, lv_pct(100));
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_top(box, 28, 0);
  lv_obj_t* sp = lv_spinner_create(box);
  lv_spinner_set_anim_params(sp, 900, 240);
  lv_obj_set_size(sp, 32, 32);
  lv_obj_set_style_arc_width(sp, 3, 0);
  lv_obj_set_style_arc_color(sp, ui::color::surface2, 0);
  lv_obj_set_style_arc_width(sp, 3, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(sp, ui::color::accent, LV_PART_INDICATOR);
  lv_obj_set_style_margin_bottom(sp, 6, 0);
  label(box, title, ui::font_body, ui::color::text);
  if (hint && *hint) {
    lv_obj_t* h = label(box, hint, ui::font_small, ui::color::text_dim);
    lv_obj_set_width(h, lv_pct(85));
    lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
  }
  return box;
}

// ---------------------------------------------------------------- data
bool find_contact(const uint8_t key[32], Contact& out) { return nodes_mesh::contact_find(key, 32, out); }

Origin my_origin() {
  Origin o{false, 0, 0};
  gps::Fix f = gps::fix();
  if (gps::enabled() && f.valid) { o = {true, f.lat, f.lon}; return o; }
  mesh_api::SelfInfo s = mesh_api::self();
  if (s.lat != 0 || s.lon != 0) o = {true, s.lat, s.lon};
  return o;
}

static void load_contacts() {
  int n = nodes_mesh::contact_count();
  if (n > g_cap) {
    free(g_all);
    free(g_sel);
    g_cap = n + 16;
    g_all = (Contact*)malloc(sizeof(Contact) * g_cap);
    g_sel = (uint16_t*)malloc(sizeof(uint16_t) * g_cap);
    if (!g_all || !g_sel) { free(g_all); free(g_sel); g_all = nullptr; g_sel = nullptr; g_cap = 0; g_n = 0; return; }
  }
  g_n = 0;
  for (int i = 0; i < n; i++) if (nodes_mesh::contact_at(i, g_all[g_n])) g_n++;
}

static void free_contacts() {
  free(g_all);
  free(g_sel);
  g_all = nullptr; g_sel = nullptr;
  g_cap = g_n = g_nsel = 0;
}

// ---------------------------------------------------------------- navigation
static void build(View v);

static void go_async(void* v) {
  if (g_root) build((View)(intptr_t)v);
}
void go(View v) { lv_async_call(go_async, (void*)(intptr_t)v); }

// ---------------------------------------------------------------- list
static const char* FILTER_LABEL[F_COUNT] = {"Tous", "Favoris", "Répéteurs", "Salons", "Capteurs"};
static const char* SORT_LABEL[S_COUNT] = {"Récents", "Distance", "Nom"};

static void rebuild_list_keep_focus();

// Remembers the focused contact row so the rebuilt list lands on it again.
static void remember_focus() {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  int i = f && g_list && lv_obj_get_parent(f) == g_list ? (int)(intptr_t)lv_obj_get_user_data(f) - 1 : -1;
  if (i >= 0 && i < g_n) { memcpy(g_focus_key, g_all[i].pub_key, 32); g_has_focus_key = true; }
}

static void on_row_key(lv_event_t* e) {
  uint32_t k = lv_event_get_key(e);
  size_t len = strlen(g_query);
  if (k == LV_KEY_BACKSPACE) {
    if (!len) return;
    while (len && ((unsigned char)g_query[len - 1] & 0xC0) == 0x80) len--;   // whole UTF-8 char
    g_query[len ? len - 1 : 0] = 0;
  } else if (k >= 32 && k != 127 && k < 0x110000 && !(k == ' ' && !len)) {
    char u[5] = {0};
    if (k < 0x80) u[0] = (char)k;
    else if (k < 0x800) { u[0] = (char)(0xC0 | k >> 6); u[1] = (char)(0x80 | (k & 63)); }
    else return;
    if (len + strlen(u) >= sizeof g_query) return;
    strcat(g_query, u);
  } else {
    return;
  }
  g_start = 0;
  g_has_focus_key = false;
  go(V_LIST);
}

static void on_row_click(lv_event_t* e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < 0 || i >= g_n) return;
  memcpy(g_key, g_all[i].pub_key, 32);
  memcpy(g_focus_key, g_key, 32);
  g_has_focus_key = true;
  go(V_DETAIL);
}

static void on_found_click(lv_event_t*) {
  g_has_focus_key = false;
  go(V_FOUND);
}

static void on_me_click(lv_event_t*) {
  g_has_focus_key = false;
  go(V_ME);
}

// One page of rows at a time keeps the object count flat with hundreds of contacts.
static void on_page(lv_event_t* e) {
  int dir = (int)(intptr_t)lv_event_get_user_data(e);
  int start = g_start + dir * PAGE;
  if (start < 0 || start >= g_nsel) return;
  // Moving down lands on the page's first row, moving up on its last.
  int k = dir > 0 ? start : (start + PAGE - 1 < g_nsel ? start + PAGE - 1 : g_nsel - 1);
  memcpy(g_focus_key, g_all[g_sel[k]].pub_key, 32);
  g_has_focus_key = true;
  go(V_LIST);
}


static lv_obj_t* list_row(lv_obj_t* list) {
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), ROW_H);
  lv_obj_set_style_radius(r, 8, 0);
  focus_ring(r);
  lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(r, on_row_key, LV_EVENT_KEY, nullptr);
  lv_group_add_obj(ui::group(), r);
  return r;
}

static lv_obj_t* page_row(lv_obj_t* list, int dir, int count, int left) {
  lv_obj_t* r = list_row(list);
  lv_obj_set_height(r, 34);
  lv_obj_add_event_cb(r, on_page, LV_EVENT_CLICKED, (void*)(intptr_t)dir);
  char t[48];
  snprintf(t, sizeof t, dir > 0 ? "Afficher les %d suivants" : "Afficher les %d précédents", count);
  lv_obj_t* l = label(r, t, ui::font_body, ui::color::accent);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 44, 0);
  lv_obj_t* ic = label(r, dir > 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, ui::font_small, ui::color::accent);
  lv_obj_align(ic, LV_ALIGN_LEFT_MID, 14, 0);
  if (left > 0) {
    snprintf(t, sizeof t, "%d restants", left);
    lv_obj_t* l2 = label(r, t, ui::font_small, ui::color::text_faint);
    lv_obj_align(l2, LV_ALIGN_RIGHT_MID, -8, 0);
  }
  return r;
}

static lv_obj_t* row_text(lv_obj_t* r, const char* title, const char* detail, int right_w) {
  lv_obj_t* t = label(r, title, ui::font_body, ui::color::text);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_width(t, 308 - 44 - right_w);
  lv_obj_set_pos(t, 44, 3);
  lv_obj_t* d = label(r, detail, ui::font_small, ui::color::text_dim);
  lv_label_set_long_mode(d, LV_LABEL_LONG_DOT);
  lv_obj_set_width(d, 308 - 44 - right_w);
  lv_obj_set_pos(d, 44, 22);
  return t;
}

static lv_obj_t* contact_row(lv_obj_t* list, int i, const Origin& me, uint32_t now) {
  const Contact& c = g_all[i];
  lv_obj_t* r = list_row(list);
  lv_obj_add_event_cb(r, on_row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  lv_obj_set_user_data(r, (void*)(intptr_t)(i + 1));   // 0 = not a contact row
  lv_obj_t* av = avatar(r, c, 32);
  lv_obj_align(av, LV_ALIGN_LEFT_MID, 4, 0);

  char hops[16], ago[24], detail[48];
  const char* p = path_label(c.path_len, hops, sizeof hops);
  fmt_ago(now, c.last_heard, ago, sizeof ago);
  if (*ago) snprintf(detail, sizeof detail, "%s · %s", p, ago);
  else snprintf(detail, sizeof detail, "%s", p);

  int right_w = 8;
  if (me.valid && has_pos(c)) {
    double lat = c.lat_e6 / 1e6, lon = c.lon_e6 / 1e6;
    char dist[16];
    fmt_distance(distance_m(me.lat, me.lon, lat, lon), dist, sizeof dist);
    double b = bearing_deg(me.lat, me.lon, lat, lon);
    lv_obj_t* dl = label(r, dist, ui::font_small, ui::color::text_dim);
    lv_obj_align(dl, LV_ALIGN_TOP_RIGHT, -8, 5);
    lv_obj_t* cl = label(r, cardinal(b), ui::font_small, ui::color::text_faint);
    lv_obj_align(cl, LV_ALIGN_TOP_RIGHT, -8, 22);
    lv_obj_t* ar = arrow(r, 10, b, ui::color::text_faint);
    lv_obj_align_to(ar, cl, LV_ALIGN_OUT_LEFT_MID, -3, 0);
    right_w = 64;
  }
  row_text(r, c.name, detail, right_w);
  return r;
}

static void on_filter(lv_event_t* e) {
  Filter f = (Filter)(intptr_t)lv_event_get_user_data(e);
  if (f == g_filter) return;
  g_filter = f;
  g_refocus = RF_FILTER;
  g_start = 0;
  g_has_focus_key = false;
  go(V_LIST);
}

static void on_sort(lv_event_t*) {
  g_sort = (Sort)((g_sort + 1) % S_COUNT);
  if (g_sort == S_DISTANCE && !my_origin().valid) g_sort = S_NAME;   // nothing to measure from
  settings::set_int("nodes_sort", g_sort);
  g_refocus = RF_SORT;
  g_start = 0;
  g_has_focus_key = false;
  go(V_LIST);
}

static void on_clear_search(lv_event_t*) {
  g_query[0] = 0;
  g_has_focus_key = false;
  g_start = 0;
  go(V_LIST);
}

static void on_advert(lv_event_t*) {
  mesh_api::send_advert(true);
  ui::toast("Annonce envoyée à tout le réseau", ui::Toast::Ok);
}

static lv_obj_t* g_focus_target;
static lv_obj_t* g_controls[8];   // filter / search / sort: focus order after the rows
static int g_ncontrols;
static void control(lv_obj_t* o) {
  lv_obj_add_event_cb(o, on_row_key, LV_EVENT_KEY, nullptr);
  if (g_ncontrols < 8) g_controls[g_ncontrols++] = o;
}

// Segmented filter: segment widths follow their labels, spare room shared equally.
static void filter_bar(lv_obj_t* root) {
  lv_obj_t* bar = lv_obj_create(root);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, ui::W - 12, 32);
  lv_obj_set_style_margin_left(bar, 6, 0);
  lv_obj_set_style_margin_top(bar, 6, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, ui::color::surface, 0);
  lv_obj_set_style_radius(bar, 9, 0);
  lv_obj_set_style_pad_all(bar, 2, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  int tw[F_COUNT], sum = 0;
  for (int i = 0; i < F_COUNT; i++) { tw[i] = lv_text_get_width(FILTER_LABEL[i], strlen(FILTER_LABEL[i]), ui::font_small, 0); sum += tw[i]; }
  int spare = (ui::W - 12 - 4) - sum, used = 0;
  for (int i = 0; i < F_COUNT; i++) {
    int w = tw[i] + spare / F_COUNT;
    if (i == F_COUNT - 1) w = (ui::W - 12 - 4) - used;
    used += w;
    lv_obj_t* s = lv_button_create(bar);
    lv_obj_remove_style_all(s);
    lv_obj_set_size(s, w, 28);
    lv_obj_set_style_radius(s, 7, 0);
    bool on = i == g_filter;
    lv_obj_set_style_bg_opa(s, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(s, ui::color::surface2, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(s, ui::color::line, LV_STATE_PRESSED);
    focus_ring(s);
    lv_obj_t* l = label(s, FILTER_LABEL[i], ui::font_small, on ? ui::color::text : ui::color::text_dim);
    lv_obj_center(l);
    if (on && g_refocus == RF_FILTER) g_focus_target = s;
    lv_obj_add_event_cb(s, on_filter, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    control(s);
  }
}

static void search_bar(lv_obj_t* root, int results) {
  lv_obj_t* bar = lv_obj_create(root);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, ui::W - 12, 32);
  lv_obj_set_style_margin_left(bar, 6, 0);
  lv_obj_set_style_margin_top(bar, 6, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, ui::color::surface, 0);
  lv_obj_set_style_border_width(bar, 1, 0);
  lv_obj_set_style_border_color(bar, ui::color::line, 0);
  lv_obj_set_style_radius(bar, 9, 0);
  lv_obj_set_style_pad_left(bar, 10, 0);
  lv_obj_set_style_pad_right(bar, 2, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(bar, 8, 0);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* qrow = hstack(bar, 1);
  lv_obj_set_flex_grow(qrow, 1);
  lv_obj_t* ql = label(qrow, g_query, ui::font_body, ui::color::text);
  lv_label_set_long_mode(ql, LV_LABEL_LONG_CLIP);   // 23 chars at most, fits beside the count
  lv_obj_set_style_max_width(ql, 180, 0);
  lv_obj_t* caret = lv_obj_create(qrow);
  lv_obj_remove_style_all(caret);
  lv_obj_set_size(caret, 2, 16);
  lv_obj_set_style_bg_opa(caret, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(caret, ui::color::accent, 0);
  char n[24];
  snprintf(n, sizeof n, results == 1 ? "1 résultat" : "%d résultats", results);
  label(bar, n, ui::font_small, ui::color::text_dim);
  lv_obj_t* x = lv_button_create(bar);
  lv_obj_remove_style_all(x);
  lv_obj_set_size(x, 28, 26);
  lv_obj_set_style_radius(x, 7, 0);
  lv_obj_set_style_bg_opa(x, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(x, ui::color::surface2, 0);
  focus_ring(x);
  lv_obj_center(label(x, LV_SYMBOL_CLOSE, ui::font_small, ui::color::text));
  lv_obj_add_event_cb(x, on_clear_search, LV_EVENT_CLICKED, nullptr);
  control(x);
}

static void sort_button(lv_obj_t* header) {
  lv_obj_t* b = lv_button_create(header);
  lv_obj_remove_style_all(b);
  lv_obj_set_height(b, 28);
  lv_obj_set_style_pad_hor(b, 8, 0);
  lv_obj_set_style_radius(b, 7, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(b, ui::color::surface2, LV_STATE_PRESSED);
  focus_ring(b);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(b, 5, 0);
  label(b, "Tri", ui::font_small, ui::color::text_faint);
  label(b, SORT_LABEL[g_sort], ui::font_small, ui::color::text);
  lv_obj_add_event_cb(b, on_sort, LV_EVENT_CLICKED, nullptr);
  control(b);
  if (g_refocus == RF_SORT) g_focus_target = b;
}

static void build_list(lv_obj_t* root) {
  load_contacts();
  Origin me = my_origin();
  if (g_sort == S_DISTANCE && !me.valid) g_sort = S_RECENT;
  g_nsel = g_all ? select(g_all, g_n, g_filter, g_query, g_sort, me, g_sel) : 0;
  if (g_start >= g_nsel) g_start = 0;
  if (g_has_focus_key)   // show the page holding the remembered row
    for (int k = 0; k < g_nsel; k++)
      if (!memcmp(g_all[g_sel[k]].pub_key, g_focus_key, 32)) { g_start = k / PAGE * PAGE; break; }

  char count[16];
  snprintf(count, sizeof count, "%d", g_n);
  lv_obj_t* h = ui::header(root, "Nœuds");
  lv_obj_t* cnt = label(h, count, ui::font_small, ui::color::text_faint);
  lv_obj_move_to_index(cnt, 2);
  lv_obj_set_style_pad_left(cnt, 4, 0);
  lv_obj_set_flex_grow(lv_obj_get_child(h, 1), 0);
  lv_obj_set_flex_grow(cnt, 1);
  g_focus_target = nullptr;
  g_ncontrols = 0;
  if (*g_query) search_bar(root, g_nsel);
  else filter_bar(root);
  sort_button(h);

  g_list = ui::column(root);
  lv_obj_set_style_pad_row(g_list, 2, 0);
  lv_obj_set_style_pad_top(g_list, 6, 0);
  uint32_t now = mesh_api::now();
  lv_obj_t* first = nullptr;

  if (g_start > 0) page_row(g_list, -1, PAGE, 0);
  if (!*g_query && g_filter == F_ALL && g_start == 0) {   // my own card first
    mesh_api::SelfInfo s = mesh_api::self();
    lv_obj_t* r = list_row(g_list);
    lv_obj_add_event_cb(r, on_me_click, LV_EVENT_CLICKED, nullptr);
    char ini[12];
    initials(s.name, ini, sizeof ini);
    lv_obj_t* av = avatar_text(r, ini, 32, ui::color::surface2, ui::color::accent, ui::font_small);
    lv_obj_align(av, LV_ALIGN_LEFT_MID, 4, 0);
    row_text(r, s.name, "Ma carte de contact", 24);
    lv_obj_t* chev = label(r, LV_SYMBOL_RIGHT, ui::font_small, ui::color::text_faint);
    lv_obj_align(chev, LV_ALIGN_RIGHT_MID, -10, 0);
    first = r;
  }

  if (!*g_query && g_filter == F_ALL && g_start == 0 && found_count()) {
    lv_obj_t* r = list_row(g_list);
    lv_obj_add_event_cb(r, on_found_click, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* av = avatar_text(r, LV_SYMBOL_PLUS, 32, ui::color::surface2, ui::color::accent, ui::font_body);
    lv_obj_align(av, LV_ALIGN_LEFT_MID, 4, 0);
    char t[40];
    snprintf(t, sizeof t, g_nfound == 1 ? "1 nœud découvert" : "%d nœuds découverts", g_nfound);
    row_text(r, t, "Entendus, pas encore ajoutés", 24);
  }

  if (g_nsel == 0) {
    if (*g_query) {
      char t[64];
      snprintf(t, sizeof t, "Aucun nœud ne correspond à « %s »", g_query);
      lv_obj_t* box = ui::empty_state(g_list, LV_SYMBOL_LIST, t, "Cherchez un nom ou le début d’une clé.");
      lv_obj_set_style_pad_top(box, 18, 0);
    } else if (g_filter == F_ALL) {
      lv_obj_t* box = ui::empty_state(g_list, LV_SYMBOL_WIFI, "Aucun nœud pour l’instant",
                                      "Ils apparaissent dès qu’une annonce est captée. Faites-vous connaître :");
      lv_obj_set_style_pad_top(box, 6, 0);
      lv_obj_t* b = ui::button(box, "Annoncer ma présence", true, on_advert, nullptr);
      lv_obj_set_style_margin_top(b, 6, 0);
      lv_obj_add_event_cb(b, on_row_key, LV_EVENT_KEY, nullptr);
    } else {
      static const char* T[F_COUNT] = {"", "Aucun favori", "Aucun répéteur", "Aucun salon", "Aucun capteur"};
      static const char* I[F_COUNT] = {"", LV_SYMBOL_OK, LV_SYMBOL_WIFI, LV_SYMBOL_HOME, LV_SYMBOL_EYE_OPEN};
      const char* hint = g_filter == F_FAV ? "Ouvrez un nœud et activez « Favori »."
                                           : "Ils apparaîtront ici dès leur première annonce captée.";
      lv_obj_t* box = ui::empty_state(g_list, I[g_filter], T[g_filter], hint);
      lv_obj_set_style_pad_top(box, 18, 0);
    }
  }

  lv_obj_t* focus = nullptr;
  int end = g_start + PAGE < g_nsel ? g_start + PAGE : g_nsel;
  for (int k = g_start; k < end; k++) {
    int i = g_sel[k];
    lv_obj_t* r = contact_row(g_list, i, me, now);
    if (!first) first = r;
    if (g_has_focus_key && !memcmp(g_all[i].pub_key, g_focus_key, 32)) focus = r;
  }
  if (end < g_nsel) {
    int left = g_nsel - end;
    page_row(g_list, 1, left < PAGE ? left : PAGE, left);
  }
  for (int i = 0; i < g_ncontrols; i++) lv_group_add_obj(ui::group(), g_controls[i]);
  // Focus: the remembered row, else the control that rebuilt the list, else the first row.
  lv_obj_t* f = focus ? focus : g_focus_target ? g_focus_target : first;
  if (f) {
    kfocus(f);
    lv_obj_scroll_to_view_recursive(f, LV_ANIM_OFF);
  }
  g_focus_target = nullptr;
  g_has_focus_key = false;
}

// ---------------------------------------------------------------- shell
static void build(View v) {
  lv_group_remove_all_objs(ui::group());
  lv_obj_clean(g_root);
  g_list = nullptr;
  g_view = v;
  if (v == V_LIST) build_list(g_root);
  else build_view(v, g_root);
  // Kit widgets don't scroll themselves into view when the trackball focuses them.
  lv_group_t* g = ui::group();
  for (uint32_t i = 0; i < lv_group_get_obj_count(g); i++) {
    lv_obj_t* o = lv_group_get_obj_by_index(g, i);
    lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_USER_1)) ui::solid_focus(o);
  }
  lv_obj_t* f = lv_group_get_focused(g);
  if (f) lv_obj_scroll_to_view_recursive(f, LV_ANIM_OFF);
}

static void create(lv_obj_t* root) {
  g_root = root;
  g_start = 0;
  g_query[0] = 0;
  g_sort = (Sort)settings::get_int("nodes_sort", S_RECENT);
  if (g_sort >= S_COUNT) g_sort = S_RECENT;
  const char* arg = ui::open_arg();
  Contact c;
  // back from a chat, the map, the network sheet or Merle: the node's page again
  if (ui::came_back() && (g_view == V_DETAIL || g_view == V_TELEMETRY) && find_contact(g_key, c)) {
    build(V_DETAIL);
    return;
  }
  g_direct = false;
  if (!strncmp(arg, "key:", 4) && from_hex(arg + 4, g_key, 32) && find_contact(g_key, c)) {
    g_direct = true;
    build(V_DETAIL);
  } else if (!strcmp(arg, "me")) {
    g_direct = true;
    build(V_ME);
  } else {
    build(V_LIST);
  }
}

static void destroy() {
  g_root = nullptr;
  g_list = nullptr;
  g_focus_target = nullptr;
  views_reset();
  free_contacts();
}

static bool on_back() {
  if (g_view == V_LIST) {
    if (*g_query) { remember_focus(); g_query[0] = 0; go(V_LIST); return true; }   // back first clears the search
    return false;
  }
  View to = V_LIST;
  switch (g_view) {
    case V_STATUS: case V_TRACE: case V_LOGIN: case V_QR: case V_TELEMETRY: case V_PATH: case V_CONSOLE: to = V_DETAIL; break;
    case V_DETAIL: case V_ME: if (g_direct) return false; to = V_LIST; break;
    default: break;
  }
  if (to == V_LIST) { memcpy(g_focus_key, g_key, 32); g_has_focus_key = g_view == V_DETAIL; }
  go(to);
  return true;
}

static void on_mesh(const mesh_api::Event& ev, void*) {
  if (ev.type == mesh_api::EV_CONTACT && ev.contact) {
    Contact stored;
    bool kept = nodes_mesh::contact_find(ev.contact->pub_key, 32, stored);
    // EV_CONTACT also fires for nodes MeshCore did not store: never announce those as added.
    bool news = kept ? ev.is_new : found_note(*ev.contact);
    if (news && !kept && mesh_api::contact_count() >= mesh_api::contact_max()) {
      if (!g_full_told) ui::toast("Carnet plein : les nouveaux nœuds ne sont plus ajoutés", ui::Toast::Warn);
      g_full_told = true;
      news = false;
      g_dirty = true;
    }
    if (news) {
      if (!g_new_count) {
        snprintf(g_new_name, sizeof g_new_name, "%s", ev.contact->name);
        g_new_type = ev.contact->type;
        g_new_unstored = !kept;
      }
      g_new_count++;
      g_new_at = sys::millis();
      g_dirty = true;
    }
  }
  views_on_event(ev);
}

static void boot() {
  mesh_api::subscribe(on_mesh, nullptr);
  nodes_mesh::boot();
}

static void bg_loop() {
  nodes_mesh::loop();
  views_loop();
  if (g_new_count && sys::millis() - g_new_at > 1200) {   // a quiet moment after a burst
    char t[64];
    if (g_new_count == 1 && g_new_unstored) {
      snprintf(t, sizeof t, "Découvert, non ajouté : %s", g_new_name);
    } else if (g_new_count == 1) {
      static const char* W[] = {"Nouveau contact", "Nouveau contact", "Nouveau répéteur", "Nouveau salon", "Nouveau capteur"};
      snprintf(t, sizeof t, "%s : %s", W[g_new_type < 5 ? g_new_type : 0], g_new_name);
    } else {
      snprintf(t, sizeof t, "%d nouveaux nœuds à portée", g_new_count);
    }
    ui::toast(t, ui::Toast::Info);
    g_new_count = 0;
  }
  if (g_dirty && !g_new_count && g_root && g_view == V_LIST) {   // once per burst, with the toast
    g_dirty = false;
    rebuild_list_keep_focus();
  }
}

static void rebuild_list_keep_focus() {
  remember_focus();
  build(V_LIST);
}

}  // namespace nodes

App app_nodes = {"nodes", "Nœuds", LV_SYMBOL_LIST, 0, nodes::create, nodes::destroy, nodes::on_back,
                 nodes::boot, nodes::bg_loop, false};
