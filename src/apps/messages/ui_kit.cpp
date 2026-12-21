// Small widgets the shared kit (ui.h) does not have yet, built from ui:: tokens and fonts only.
#include "messages_ui.h"
#include "msg_codec.h"
#include "core/mesh_api.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace msgapp {

static void focus_style(lv_obj_t* o) {
  lv_obj_set_style_outline_width(o, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(o, ui::color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_pad(o, 1, LV_STATE_FOCUS_KEY);
}

lv_obj_t* icon_button(lv_obj_t* parent, const char* symbol, lv_event_cb_t cb, void* user) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, 28, 28);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface2, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(b, ui::color::surface2, LV_STATE_PRESSED);
  focus_style(b);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, symbol);
  lv_obj_set_style_text_color(l, ui::color::text_dim, 0);
  lv_obj_set_style_text_color(l, ui::color::text, LV_STATE_FOCUSED);
  lv_obj_center(l);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  lv_group_add_obj(ui::group(), b);
  return b;
}

// Sender colours: LVGL's material palette (lightened for the dark theme), never yellow, which is
// reserved for the brand accent and our own bubbles.
lv_color_t sender_color(const char* name) {
  static const lv_palette_t P[] = {LV_PALETTE_LIGHT_BLUE, LV_PALETTE_PINK, LV_PALETTE_LIGHT_GREEN, LV_PALETTE_ORANGE,
                                   LV_PALETTE_PURPLE, LV_PALETTE_CYAN, LV_PALETTE_RED, LV_PALETTE_TEAL};
  return lv_palette_lighten(P[msg::color_index(name, 8)], 2);
}

lv_obj_t* avatar(lv_obj_t* parent, const char* name, bool channel, int size) {
  lv_obj_t* a = lv_obj_create(parent);
  lv_obj_remove_style_all(a);
  lv_obj_set_size(a, size, size);
  lv_obj_set_style_radius(a, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
  lv_color_t c = channel ? ui::color::text_dim : sender_color(name);
  lv_obj_set_style_bg_color(a, channel ? ui::color::bg : lv_color_mix(c, ui::color::bg, LV_OPA_30), 0);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* l = lv_label_create(a);
  char g[40] = "#";
  if (!channel || name[0] != '#') {   // first letter or whole emoji (flag, skin tone...), upper-cased when ASCII
    const char* p = name;
    while (*p == ' ' || *p == '#') p++;
    const char* q = p;
    uint32_t first = msg::utf8_next(q);
    for (int k = 0; *q && k < 8; k++) {   // glue what belongs to the first emoji
      const char* r = q;
      uint32_t c = msg::utf8_next(r);
      bool glue = c == 0xFE0F || c == 0x20E3 || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F) ||
                  (k == 0 && first >= 0x1F1E6 && first <= 0x1F1FF && c >= 0x1F1E6 && c <= 0x1F1FF);
      if (c == 0x200D && *r) { msg::utf8_next(r); glue = true; }
      if (!glue) break;
      q = r;
    }
    size_t n = (size_t)(q - p);
    if (n == 0 || n >= sizeof g) { g[0] = '?'; n = 1; } else memcpy(g, p, n);
    g[n] = 0;
    if (g[0] >= 'a' && g[0] <= 'z') g[0] = (char)(g[0] - 32);
  }
  lv_label_set_text(l, g);
  lv_obj_set_style_text_color(l, channel ? ui::color::text_dim : c, 0);
  lv_obj_set_style_text_font(l, size >= 30 ? ui::font_title : ui::font_body, 0);
  lv_obj_center(l);
  return a;
}

lv_obj_t* pill(lv_obj_t* parent, const char* text, bool strong) {
  lv_obj_t* p = lv_label_create(parent);
  lv_label_set_text(p, text);
  lv_obj_set_style_text_font(p, ui::font_small, 0);
  lv_obj_set_style_text_color(p, strong ? ui::color::on_accent : ui::color::text_dim, 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(p, strong ? ui::color::accent : ui::color::surface2, 0);
  lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(p, 6, 0);
  lv_obj_set_style_pad_ver(p, 1, 0);
  lv_obj_set_style_min_width(p, 18, 0);
  lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
  return p;
}

lv_obj_t* hint(lv_obj_t* parent, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(l, ui::font_small, 0);
  lv_obj_set_style_text_color(l, ui::color::text_dim, 0);
  lv_obj_set_style_pad_hor(l, 4, 0);
  return l;
}

lv_obj_t* screen_column(lv_obj_t* root) {
  lv_obj_t* c = ui::column(root);
  lv_obj_set_style_pad_hor(c, 8, 0);
  lv_obj_set_style_pad_top(c, 6, 0);
  lv_obj_set_style_pad_bottom(c, 8, 0);
  lv_obj_set_style_pad_row(c, 4, 0);
  return c;
}

lv_obj_t* choice_row(lv_obj_t* list, const char* title, const char* detail, bool selected, lv_event_cb_t cb, void* user) {
  lv_obj_t* r = ui::row(list, nullptr, title, detail, nullptr, cb, user);
  lv_obj_t* mark = lv_label_create(r);
  lv_label_set_text(mark, selected ? LV_SYMBOL_OK : "");
  lv_obj_set_style_text_color(mark, ui::color::accent, 0);
  lv_obj_set_width(mark, 16);
  return r;
}

// ---------------------------------------------------------------- sheet
static lv_obj_t* g_scrim;
static lv_group_t* g_sheet_group;

static void set_indev_group(lv_group_t* grp) {
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
    if (lv_indev_get_type(i) == LV_INDEV_TYPE_KEYPAD || lv_indev_get_type(i) == LV_INDEV_TYPE_ENCODER)
      lv_indev_set_group(i, grp);
}

bool sheet_is_open() { return g_scrim != nullptr; }

void sheet_close() {
  if (!g_scrim) return;
  lv_obj_t* s = g_scrim;
  g_scrim = nullptr;
  set_indev_group(ui::group());
  lv_group_t* g = g_sheet_group;
  g_sheet_group = nullptr;
  lv_obj_delete(s);
  if (g) lv_group_delete(g);
}

static lv_obj_t* scrim_open() {
  sheet_close();
  g_scrim = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g_scrim);
  lv_obj_set_size(g_scrim, ui::W, ui::H);
  lv_obj_add_flag(g_scrim, LV_OBJ_FLAG_CLICKABLE);
  g_sheet_group = lv_group_create();
  lv_group_set_wrap(g_sheet_group, true);
  lv_group_set_focus_cb(g_sheet_group, ui::scroll_focused_into_view);   // rows past the sheet's height
  set_indev_group(g_sheet_group);
  return g_scrim;
}

lv_obj_t* sheet_open_full() {
  lv_obj_t* s = scrim_open();
  lv_obj_set_size(s, ui::W, ui::H - ui::STATUS_H);   // the status bar stays in view
  lv_obj_set_y(s, ui::STATUS_H);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(s, ui::color::bg, 0);
  lv_obj_set_style_text_color(s, ui::color::text, 0);   // the top layer has no theme text colour to inherit
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

lv_obj_t* sheet_open(const char* title) {
  scrim_open();
  lv_obj_set_style_bg_opa(g_scrim, LV_OPA_60, 0);
  lv_obj_set_style_bg_color(g_scrim, ui::color::bg, 0);
  lv_obj_add_event_cb(g_scrim, [](lv_event_t* e) {
    if (lv_event_get_target(e) == lv_event_get_current_target(e)) sheet_close();   // tap outside
  }, LV_EVENT_CLICKED, nullptr);

  lv_obj_t* p = lv_obj_create(g_scrim);
  lv_obj_remove_style_all(p);
  lv_obj_set_width(p, ui::W);
  lv_obj_set_height(p, LV_SIZE_CONTENT);
  lv_obj_set_style_max_height(p, ui::H - ui::STATUS_H - 24, 0);
  lv_obj_align(p, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(p, ui::color::surface, 0);
  lv_obj_set_style_radius(p, 12, 0);
  lv_obj_set_style_border_side(p, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(p, 1, 0);
  lv_obj_set_style_border_color(p, ui::color::line, 0);
  lv_obj_set_style_pad_hor(p, 8, 0);
  lv_obj_set_style_pad_top(p, 6, 0);
  lv_obj_set_style_pad_bottom(p, 18, 0);   // the bottom radius sits off-screen
  lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(p, 6, 0);
  lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);   // swallow taps on the panel
  lv_obj_set_y(p, 12);

  if (title && *title) {
    lv_obj_t* t = lv_label_create(p);
    lv_label_set_text(t, title);
    lv_obj_set_width(t, lv_pct(100));
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(t, ui::font_small, 0);
    lv_obj_set_style_text_color(t, ui::color::text_dim, 0);
    lv_obj_set_style_pad_hor(t, 2, 0);
  }
  lv_obj_t* body = lv_obj_create(p);
  lv_obj_remove_style_all(body);
  lv_obj_set_width(body, lv_pct(100));
  lv_obj_set_height(body, LV_SIZE_CONTENT);
  lv_obj_set_style_max_height(body, ui::H - ui::STATUS_H - 70, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(body, 4, 0);
  lv_obj_set_style_pad_all(body, 3, 0);
  lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_ACTIVE);
  return body;
}

// Widgets created inside a sheet land in ui::group(); this moves the sheet's focusables over.
static void adopt(lv_obj_t* o) {
  if (lv_obj_get_group(o) == ui::group()) { lv_group_remove_obj(o); lv_group_add_obj(g_sheet_group, o); }
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) adopt(lv_obj_get_child(o, (int32_t)i));
}

void sheet_finish(lv_obj_t* body, lv_obj_t* focus) {
  if (!g_sheet_group) return;
  adopt(body);
  if (focus) lv_group_focus_obj(focus);
}

// ---------------------------------------------------------------- time
static void local(uint32_t ts, struct tm& tm) { time_t t = ts; localtime_r(&t, &tm); }

void format_clock(uint32_t ts, char* out, size_t cap) {
  struct tm tm;
  local(ts, tm);
  snprintf(out, cap, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

void format_day(uint32_t ts, char* out, size_t cap) {
  static const char* const D[] = {"dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"};
  static const char* const M[] = {"janvier", "février", "mars", "avril", "mai", "juin", "juillet",
                                  "août", "septembre", "octobre", "novembre", "décembre"};
  struct tm a, b;
  local(mesh_api::now(), a);
  local(ts, b);
  int days = (a.tm_year - b.tm_year) * 365 + (a.tm_yday - b.tm_yday);
  if (days <= 0) snprintf(out, cap, "Aujourd’hui");
  else if (days == 1) snprintf(out, cap, "Hier");
  else snprintf(out, cap, "%s %d %s", D[b.tm_wday], b.tm_mday, M[b.tm_mon]);
}

void format_ago(uint32_t ts, char* out, size_t cap) {
  struct tm a, b;
  uint32_t now = mesh_api::now();
  local(now, a);
  local(ts, b);
  msg::Clock n{a.tm_year, a.tm_yday, a.tm_wday, a.tm_hour, a.tm_min, a.tm_mday, a.tm_mon};
  msg::Clock t{b.tm_year, b.tm_yday, b.tm_wday, b.tm_hour, b.tm_min, b.tm_mday, b.tm_mon};
  msg::relative_time(out, cap, now, ts, n, t);
}
}  // namespace msgapp
