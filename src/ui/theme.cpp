// Design tokens, shared styles and widgets ("Chirp": zinc, black, Belgian yellow). See docs/DESIGN.md.
#include "internal.h"
#include "palette.h"
#include "core/settings.h"
#include "src/themes/lv_theme_private.h"   // lv_theme_t layout, to derive our theme from the default
#include "src/misc/lv_area_private.h"      // lv_area_intersect
#include <initializer_list>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

LV_FONT_DECLARE(bml_archivo_12)
LV_FONT_DECLARE(bml_archivo_12b)
LV_FONT_DECLARE(bml_archivo_14)
LV_FONT_DECLARE(bml_archivo_14b)
LV_FONT_DECLARE(bml_archivo_18)
LV_FONT_DECLARE(bml_archivo_28)
LV_FONT_DECLARE(bml_archivo_56)
LV_FONT_DECLARE(bml_b612_12)
LV_FONT_DECLARE(bml_emoji_20)

namespace ui {
namespace color {
// Filled from the chosen canvas and accent by load_tokens().
lv_color_t bg, surface, surface2, line, text, text_dim, text_faint;
lv_color_t accent, on_accent, ok, warn, danger, info;
const lv_color_t paper = lv_color_hex(0xFAFAFA);
}  // namespace color

const lv_font_t* font_small = &bml_archivo_12;
const lv_font_t* font_body = &bml_archivo_14;
const lv_font_t* font_title = &bml_archivo_18;
const lv_font_t* font_display = &bml_archivo_28;
const lv_font_t* font_mono = &bml_b612_12;
const lv_font_t* font_small_strong = &bml_archivo_12b;
const lv_font_t* font_body_strong = &bml_archivo_14b;
const lv_font_t* font_hero = &bml_archivo_56;
const lv_font_t* font_emoji = &bml_emoji_20;

// ---------------- theme ----------------
static int g_accent, g_canvas, g_generation;
static bool g_force_dark;

static const palette::Canvas& shown_canvas() {
  const palette::Canvas& c = palette::CANVASES[g_canvas];
  return g_force_dark && c.light ? palette::CANVASES[0] : c;
}

static void load_tokens() {
  const palette::Canvas& c = shown_canvas();
  uint32_t a = c.light ? palette::ACCENTS[g_accent].light : palette::ACCENTS[g_accent].dark;
  color::bg = lv_color_hex(c.bg);
  color::surface = lv_color_hex(c.surface);
  color::surface2 = lv_color_hex(c.surface2);
  color::line = lv_color_hex(c.line);
  color::text = lv_color_hex(c.text);
  color::text_dim = lv_color_hex(c.text_dim);
  color::text_faint = lv_color_hex(c.text_faint);
  color::accent = lv_color_hex(a);
  color::on_accent = lv_color_hex(palette::on_color(a));
  color::ok = lv_color_hex(c.ok);
  color::warn = lv_color_hex(c.warn);
  color::danger = lv_color_hex(c.danger);
  color::info = lv_color_hex(c.info);
}

// ---------------- shared styles ----------------
static lv_style_t st_row, st_row_focus, st_row_press;
static lv_style_t st_btn, st_btn_primary, st_btn_focus, st_btn_press;
static lv_style_t st_paint;        // ON_FOCUS: black text
static lv_style_t st_paint_dim;    // ON_FOCUS: black text, 65 %
static lv_style_t st_scrollbar;
static lv_style_t st_badge, st_badge_paint;
static bool g_styles_ready;

static void init_styles() {
  if (g_styles_ready) return;
  g_styles_ready = true;
  lv_style_reset(&st_row);
  lv_style_set_min_height(&st_row, ROW_H);
  lv_style_set_pad_hor(&st_row, SP2);
  lv_style_set_pad_ver(&st_row, 5);
  lv_style_set_pad_column(&st_row, 10);
  lv_style_set_radius(&st_row, 6);
  lv_style_set_bg_color(&st_row, color::bg);
  lv_style_set_bg_opa(&st_row, LV_OPA_TRANSP);
  lv_style_set_text_color(&st_row, color::text);
  lv_style_set_text_font(&st_row, font_body);
  lv_style_reset(&st_row_focus);
  lv_style_set_bg_color(&st_row_focus, color::accent);
  lv_style_set_bg_opa(&st_row_focus, LV_OPA_COVER);
  lv_style_set_text_color(&st_row_focus, color::on_accent);
  lv_style_reset(&st_row_press);
  lv_style_set_bg_color(&st_row_press, color::surface2);
  lv_style_set_bg_opa(&st_row_press, LV_OPA_COVER);

  lv_style_reset(&st_btn);
  lv_style_set_height(&st_btn, 32);
  lv_style_set_min_width(&st_btn, 32);
  lv_style_set_pad_hor(&st_btn, 14);
  lv_style_set_radius(&st_btn, 6);
  lv_style_set_bg_opa(&st_btn, LV_OPA_COVER);
  lv_style_set_bg_color(&st_btn, color::surface2);
  lv_style_set_text_color(&st_btn, color::text);
  lv_style_set_text_font(&st_btn, font_body_strong);
  lv_style_reset(&st_btn_primary);
  lv_style_set_bg_color(&st_btn_primary, color::text);
  lv_style_set_text_color(&st_btn_primary, color::bg);
  lv_style_reset(&st_btn_focus);
  lv_style_set_bg_color(&st_btn_focus, color::accent);
  lv_style_set_text_color(&st_btn_focus, color::on_accent);
  lv_style_reset(&st_btn_press);
  lv_style_set_bg_color(&st_btn_press, color::line);

  lv_style_reset(&st_paint);
  lv_style_set_text_color(&st_paint, color::on_accent);
  lv_style_reset(&st_paint_dim);
  lv_style_set_text_color(&st_paint_dim, color::on_accent);
  lv_style_set_text_opa(&st_paint_dim, 166);

  lv_style_reset(&st_scrollbar);
  lv_style_set_width(&st_scrollbar, 3);
  lv_style_set_radius(&st_scrollbar, 2);
  lv_style_set_bg_color(&st_scrollbar, color::line);
  lv_style_set_bg_opa(&st_scrollbar, LV_OPA_COVER);
  lv_style_set_pad_right(&st_scrollbar, 1);
  lv_style_set_pad_ver(&st_scrollbar, SP1);

  lv_style_reset(&st_badge);
  lv_style_set_bg_color(&st_badge, color::accent);
  lv_style_set_bg_opa(&st_badge, LV_OPA_COVER);
  lv_style_set_text_color(&st_badge, color::on_accent);
  lv_style_set_text_font(&st_badge, font_small_strong);
  lv_style_set_radius(&st_badge, LV_RADIUS_CIRCLE);
  lv_style_set_min_width(&st_badge, 16);
  lv_style_set_pad_hor(&st_badge, 5);
  lv_style_set_pad_ver(&st_badge, 1);
  lv_style_set_text_align(&st_badge, LV_TEXT_ALIGN_CENTER);
  lv_style_reset(&st_badge_paint);
  lv_style_set_bg_color(&st_badge_paint, color::on_accent);
  lv_style_set_text_color(&st_badge_paint, color::accent);
}

// ---------------- theme for raw LVGL widgets apps create themselves ----------------
static lv_theme_t g_theme;
static lv_style_t th_obj, th_ta, th_ta_focus, th_cursor, th_track, th_indic, th_knob, th_arc, th_arc_ind,
    th_check, th_check_on, th_list, th_sel, th_no_outline;

static void theme_apply_cb(lv_theme_t*, lv_obj_t* o) {
  if (lv_obj_check_type(o, &lv_label_class)) {   // labels clip or wrap; a 1 px overflow must not scroll
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return;
  }
  lv_obj_add_style(o, &st_scrollbar, LV_PART_SCROLLBAR);
  if (lv_obj_check_type(o, &lv_obj_class)) {
    if (lv_obj_get_parent(o)) lv_obj_add_style(o, &th_obj, 0);   // raw lv_obj = a quiet card
  } else if (lv_obj_check_type(o, &lv_button_class)) {
    lv_obj_add_style(o, &st_btn, 0);
    lv_obj_add_style(o, &st_btn_focus, LV_STATE_FOCUSED);
    lv_obj_add_style(o, &th_no_outline, LV_STATE_FOCUS_KEY);
    lv_obj_add_style(o, &st_btn_press, LV_STATE_PRESSED);
  } else if (lv_obj_check_type(o, &lv_textarea_class)) {
    lv_obj_add_style(o, &th_ta, 0);
    lv_obj_add_style(o, &th_ta_focus, LV_STATE_FOCUSED);
    lv_obj_add_style(o, &th_ta_focus, LV_STATE_FOCUS_KEY);   // beats the default theme's focus outline
    lv_obj_add_style(o, &th_cursor, LV_PART_CURSOR | LV_STATE_FOCUSED);
  } else if (lv_obj_check_type(o, &lv_bar_class) || lv_obj_check_type(o, &lv_slider_class)) {
    lv_obj_add_style(o, &th_track, 0);
    lv_obj_add_style(o, &th_indic, LV_PART_INDICATOR);
    lv_obj_add_style(o, &th_knob, LV_PART_KNOB);
  } else if (lv_obj_check_type(o, &lv_switch_class)) {
    lv_obj_add_style(o, &th_track, 0);
    lv_obj_add_style(o, &th_indic, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_style(o, &th_knob, LV_PART_KNOB);
  } else if (lv_obj_check_type(o, &lv_arc_class) || lv_obj_check_type(o, &lv_spinner_class)) {
    lv_obj_add_style(o, &th_arc, 0);
    lv_obj_add_style(o, &th_arc_ind, LV_PART_INDICATOR);
  } else if (lv_obj_check_type(o, &lv_checkbox_class)) {
    lv_obj_add_style(o, &th_check, LV_PART_INDICATOR);
    lv_obj_add_style(o, &th_check_on, LV_PART_INDICATOR | LV_STATE_CHECKED);
  } else if (lv_obj_check_type(o, &lv_dropdown_class) || lv_obj_check_type(o, &lv_roller_class)) {
    lv_obj_add_style(o, &th_ta, 0);
    lv_obj_add_style(o, &th_ta_focus, LV_STATE_FOCUSED);
    lv_obj_add_style(o, &th_ta_focus, LV_STATE_FOCUS_KEY);
    lv_obj_add_style(o, &th_sel, LV_PART_SELECTED);
  } else if (lv_obj_check_type(o, &lv_dropdownlist_class)) {
    lv_obj_add_style(o, &th_list, 0);
    lv_obj_add_style(o, &th_sel, LV_PART_SELECTED);
  }
}

static void apply_theme(lv_display_t* disp);

void theme_init(lv_display_t* disp) {
  g_accent = settings::get_int("accent", 0);
  g_canvas = settings::get_int("canvas", 0);
  if (g_accent < 0 || g_accent >= palette::ACCENT_COUNT) g_accent = 0;
  if (g_canvas < 0 || g_canvas >= palette::CANVAS_COUNT) g_canvas = 0;
  apply_theme(disp);
}

static void reapply() {
  g_generation++;
  apply_theme(lv_display_get_default());
  theme_changed();
  lv_obj_report_style_change(nullptr);
}

namespace theme {
int accent() { return g_accent; }
int canvas() { return g_canvas; }
int generation() { return g_generation; }
void set(int a, int c) {
  if (a < 0 || a >= palette::ACCENT_COUNT || c < 0 || c >= palette::CANVAS_COUNT) return;
  if (a == g_accent && c == g_canvas) return;
  g_accent = a;
  g_canvas = c;
  settings::set_int("accent", a);
  settings::set_int("canvas", c);
  reapply();
}
void force_dark(bool on) {
  if (on == g_force_dark) return;
  bool changes = palette::CANVASES[g_canvas].light;
  g_force_dark = on;
  if (changes) reapply();
}
}  // namespace theme

// Shared styles are reset and refilled in place: the objects that use them keep their pointers.
static void apply_theme(lv_display_t* disp) {
  load_tokens();
  g_styles_ready = false;
  init_styles();
  lv_style_reset(&th_obj);
  lv_style_set_bg_color(&th_obj, color::surface);
  lv_style_set_border_width(&th_obj, 0);
  lv_style_set_radius(&th_obj, 8);
  lv_style_set_pad_all(&th_obj, SP3);
  lv_style_set_text_color(&th_obj, color::text);
  lv_style_reset(&th_ta);
  lv_style_set_bg_color(&th_ta, color::surface);
  lv_style_set_bg_opa(&th_ta, LV_OPA_COVER);
  lv_style_set_border_color(&th_ta, color::line);
  lv_style_set_border_width(&th_ta, 1);
  lv_style_set_radius(&th_ta, 6);
  lv_style_set_pad_hor(&th_ta, 10);
  lv_style_set_pad_ver(&th_ta, 7);
  lv_style_set_text_color(&th_ta, color::text);
  lv_style_set_text_font(&th_ta, font_body);
  lv_style_reset(&th_no_outline);
  lv_style_set_outline_width(&th_no_outline, 0);
  lv_style_reset(&th_ta_focus);
  lv_style_set_border_color(&th_ta_focus, color::accent);
  lv_style_set_border_width(&th_ta_focus, 2);
  lv_style_set_outline_width(&th_ta_focus, 0);
  lv_style_reset(&th_cursor);
  lv_style_set_border_color(&th_cursor, color::accent);
  lv_style_set_border_width(&th_cursor, 2);
  lv_style_set_border_side(&th_cursor, LV_BORDER_SIDE_LEFT);
  lv_style_set_bg_opa(&th_cursor, LV_OPA_TRANSP);
  lv_style_reset(&th_track);
  lv_style_set_bg_color(&th_track, color::surface2);
  lv_style_set_bg_opa(&th_track, LV_OPA_COVER);
  lv_style_set_radius(&th_track, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&th_track, 0);
  lv_style_set_outline_width(&th_track, 0);
  lv_style_reset(&th_indic);
  lv_style_set_bg_color(&th_indic, color::accent);
  lv_style_set_bg_opa(&th_indic, LV_OPA_COVER);
  lv_style_set_radius(&th_indic, LV_RADIUS_CIRCLE);
  lv_style_reset(&th_knob);
  lv_style_set_bg_color(&th_knob, color::text);
  lv_style_set_bg_opa(&th_knob, LV_OPA_COVER);
  lv_style_set_radius(&th_knob, LV_RADIUS_CIRCLE);
  lv_style_set_shadow_width(&th_knob, 0);
  lv_style_reset(&th_arc);
  lv_style_set_arc_color(&th_arc, color::surface2);
  lv_style_set_arc_width(&th_arc, 3);
  lv_style_set_bg_opa(&th_arc, LV_OPA_TRANSP);
  lv_style_reset(&th_arc_ind);
  lv_style_set_arc_color(&th_arc_ind, color::accent);
  lv_style_set_arc_width(&th_arc_ind, 3);
  lv_style_reset(&th_check);
  lv_style_set_border_color(&th_check, color::line);
  lv_style_set_border_width(&th_check, 2);
  lv_style_set_radius(&th_check, 4);
  lv_style_set_bg_opa(&th_check, LV_OPA_TRANSP);
  lv_style_reset(&th_check_on);
  lv_style_set_bg_color(&th_check_on, color::accent);
  lv_style_set_bg_opa(&th_check_on, LV_OPA_COVER);
  lv_style_set_border_color(&th_check_on, color::accent);
  lv_style_set_text_color(&th_check_on, color::on_accent);
  lv_style_reset(&th_list);
  lv_style_set_bg_color(&th_list, color::surface2);
  lv_style_set_border_width(&th_list, 0);
  lv_style_set_radius(&th_list, 6);
  lv_style_set_text_color(&th_list, color::text);
  lv_style_reset(&th_sel);
  lv_style_set_bg_color(&th_sel, color::accent);
  lv_style_set_bg_opa(&th_sel, LV_OPA_COVER);
  lv_style_set_text_color(&th_sel, color::on_accent);

  lv_theme_t* base = lv_theme_default_init(disp, color::accent, color::info, !shown_canvas().light, font_body);
  g_theme = *base;
  lv_theme_set_parent(&g_theme, base);
  lv_theme_set_apply_cb(&g_theme, theme_apply_cb);
  lv_display_set_theme(disp, &g_theme);
}

// ---------------- focus painting ----------------
static void paint_tree(lv_obj_t* o, bool on) {
  uint32_t n = lv_obj_get_child_count(o);
  for (uint32_t i = 0; i < n; i++) {
    lv_obj_t* c = lv_obj_get_child(o, i);
    if (on) lv_obj_add_state(c, ON_FOCUS);
    else lv_obj_remove_state(c, ON_FOCUS);
    paint_tree(c, on);
  }
}

void sync_paint(lv_obj_t* o) { paint_tree(o, lv_obj_has_state(o, LV_STATE_FOCUSED)); }

static void paint_cb(lv_event_t* e) {
  paint_tree((lv_obj_t*)lv_event_get_current_target(e), lv_event_get_code(e) == LV_EVENT_FOCUSED);
}

void focus_surface(lv_obj_t* o, bool add_to_group) {
  lv_obj_add_event_cb(o, paint_cb, LV_EVENT_FOCUSED, nullptr);
  lv_obj_add_event_cb(o, paint_cb, LV_EVENT_DEFOCUSED, nullptr);
  if (add_to_group) lv_group_add_obj(group(), o);
  sync_paint(o);
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text ? text : "");
  if (font) lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

void one_line(lv_obj_t* l) {
  lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
}

void paint_label(lv_obj_t* l, lv_opa_t opa) {
  lv_obj_add_style(l, opa == LV_OPA_COVER ? &st_paint : &st_paint_dim, ON_FOCUS);
}

void solid_focus(lv_obj_t* o) {
  lv_obj_set_style_bg_color(o, color::accent, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_FOCUSED);
  lv_obj_set_style_text_color(o, color::on_accent, LV_STATE_FOCUSED);
  lv_obj_set_style_outline_width(o, 0, LV_STATE_FOCUS_KEY);
  focus_surface(o, false);
}

// ---------------- layout ----------------
static void back_cb(lv_event_t*) { back(); }

lv_obj_t* header(lv_obj_t* root, const char* title, const char* right) {
  lv_obj_t* h = lv_obj_create(root);
  lv_obj_remove_style_all(h);
  lv_obj_set_size(h, lv_pct(100), HEADER_H);
  lv_obj_set_style_pad_left(h, 2, 0);
  lv_obj_set_style_pad_right(h, PAD, 0);
  lv_obj_set_flex_flow(h, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(h, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(h, 2, 0);
  lv_obj_set_style_border_side(h, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(h, 1, 0);
  lv_obj_set_style_border_color(h, color::surface2, 0);
  lv_obj_remove_flag(h, LV_OBJ_FLAG_SCROLLABLE);

  // Touch target only: the trackball has its own back (left).
  lv_obj_t* b = lv_obj_create(h);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, TAP, TAP);
  lv_obj_set_style_radius(b, 6, 0);
  lv_obj_set_style_bg_color(b, color::surface2, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(b, 6);
  lv_obj_add_event_cb(b, back_cb, LV_EVENT_CLICKED, nullptr);
  lv_obj_center(label(b, LV_SYMBOL_LEFT, font_body, color::text_dim));

  lv_obj_t* t = label(h, title, font_title, color::text);
  lv_obj_set_flex_grow(t, 1);
  one_line(t);
  if (right) header_set_right(h, right);
  return h;
}

void header_set_right(lv_obj_t* h, const char* right) {
  lv_obj_t* r = lv_obj_get_child_count(h) > 2 ? lv_obj_get_child(h, 2) : nullptr;
  if (!r) {
    r = label(h, "", font_small, color::text_dim);
    lv_obj_set_height(r, lv_font_get_line_height(font_small));
  }
  // past 140 px the text ends in … (the dots need a fixed width); shorter, the label hugs it
  lv_point_t size;
  lv_text_get_size(&size, right ? right : "", font_small, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  bool cut = size.x > 140;
  lv_label_set_long_mode(r, cut ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
  lv_obj_set_width(r, cut ? 140 : LV_SIZE_CONTENT);
  lv_label_set_text(r, right ? right : "");
}

lv_obj_t* column(lv_obj_t* root) {
  lv_obj_t* c = lv_obj_create(root);
  lv_obj_remove_style_all(c);
  lv_obj_set_width(c, lv_pct(100));
  lv_obj_set_flex_grow(c, 1);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_hor(c, SP1, 0);
  lv_obj_set_style_pad_top(c, SP1, 0);
  lv_obj_set_style_pad_bottom(c, SP2, 0);
  lv_obj_set_style_pad_row(c, 0, 0);
  lv_obj_add_style(c, &st_scrollbar, LV_PART_SCROLLBAR);
  lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_scroll_dir(c, LV_DIR_VER);
  lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  return c;
}

lv_obj_t* page(lv_obj_t* root) {
  lv_obj_t* c = column(root);
  lv_obj_set_style_pad_hor(c, PAD, 0);
  lv_obj_set_style_pad_top(c, SP3, 0);
  lv_obj_set_style_pad_row(c, SP2, 0);
  return c;
}

// A keypad only sends NEXT/PREV to the group, so two invisible proxies around the page turn them into
// scroll steps: focus lands on a proxy, which scrolls the page and hands the focus back.
struct Reader { lv_obj_t *page, *prev, *next, *last; int refs; };

static void reader_proxy_cb(lv_event_t* e) {
  Reader* r = (Reader*)lv_event_get_user_data(e);
  lv_obj_t* proxy = (lv_obj_t*)lv_event_get_current_target(e);
  if (!r->page) return;   // the page is being deleted
  bool down = proxy == r->next;
  lv_group_t* g = lv_obj_get_group(r->page);
  if (r->last != r->page) {   // arriving from another control: enter the page
    lv_group_focus_obj(r->page);
    return;
  }
  int step = 3 * lv_font_get_line_height(font_body);
  int32_t room = down ? lv_obj_get_scroll_bottom(r->page) : lv_obj_get_scroll_top(r->page);
  if (room > 0) {
    lv_obj_scroll_by_bounded(r->page, 0, down ? -step : step, LV_ANIM_OFF);
    lv_group_focus_obj(r->page);
  } else if (down) {
    lv_group_focus_next(g);   // at the bottom: move on to what follows
  } else {
    lv_group_focus_prev(g);
  }
}
static void reader_focus_cb(lv_event_t* e) {
  Reader* r = (Reader*)lv_event_get_user_data(e);
  if (!r->page) return;
  r->last = (lv_obj_t*)lv_event_get_current_target(e) == r->page ? r->page : nullptr;
}
static void reader_free_cb(lv_event_t* e) {   // shared by the page and both proxies
  Reader* r = (Reader*)lv_event_get_user_data(e);
  if (lv_event_get_current_target(e) == r->page) r->page = nullptr;
  if (--r->refs == 0) free(r);
}

lv_obj_t* reader(lv_obj_t* root) {
  Reader* r = (Reader*)calloc(1, sizeof(Reader));
  r->prev = lv_obj_create(root);
  r->page = page(root);
  r->next = lv_obj_create(root);
  for (lv_obj_t* p : {r->prev, r->next}) {
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, 1, 1);
    lv_obj_add_flag(p, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_event_cb(p, reader_proxy_cb, LV_EVENT_FOCUSED, r);
    lv_obj_add_event_cb(p, reader_focus_cb, LV_EVENT_DEFOCUSED, r);
    lv_obj_add_event_cb(p, reader_free_cb, LV_EVENT_DELETE, r);
  }
  r->refs = 3;
  lv_obj_set_scrollbar_mode(r->page, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_bg_color(r->page, color::accent, LV_PART_SCROLLBAR | LV_STATE_FOCUSED);
  lv_obj_add_event_cb(r->page, reader_focus_cb, LV_EVENT_FOCUSED, r);
  lv_obj_add_event_cb(r->page, reader_free_cb, LV_EVENT_DELETE, r);
  lv_group_add_obj(group(), r->prev);
  lv_group_add_obj(group(), r->page);
  lv_group_add_obj(group(), r->next);
  lv_group_focus_obj(r->page);
  return r->page;
}

lv_obj_t* action_bar(lv_obj_t* root, const char* hint) {
  lv_obj_t* b = lv_obj_create(root);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), BAR_H);
  lv_obj_set_style_pad_hor(b, SP1, 0);
  lv_obj_set_style_pad_left(b, PAD, 0);
  lv_obj_set_style_border_side(b, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_border_color(b, color::surface2, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(b, SP2, 0);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  if (hint) {
    lv_obj_t* h = label(b, hint, font_small, color::text_faint);
    lv_obj_set_flex_grow(h, 1);
    one_line(h);
  }
  return b;
}

// Horizontal inset that puts a child's text on the PAD line, whatever its parent's padding.
static int inset(lv_obj_t* parent) {
  int v = PAD - lv_obj_get_style_pad_left(parent, 0);
  return v > 0 ? v : 0;
}

// ---------------- rows ----------------
// Row children, in order: [0] icon or avatar, [1] text column (title, detail), [2] value, then trailing.
lv_obj_t* row(lv_obj_t* list, const char* icon, const char* title, const char* detail,
              const char* value, lv_event_cb_t on_click, void* user) {
  init_styles();
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_add_style(r, &st_row, 0);
  lv_obj_add_style(r, &st_row_focus, LV_STATE_FOCUSED);
  lv_obj_add_style(r, &st_row_press, LV_STATE_PRESSED);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* i = label(r, icon, font_body, color::text_dim);
  lv_obj_set_width(i, 16);
  lv_obj_set_style_text_align(i, LV_TEXT_ALIGN_CENTER, 0);
  paint_label(i);
  if (!icon || !*icon) lv_obj_add_flag(i, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* mid = lv_obj_create(r);
  lv_obj_remove_style_all(mid);
  lv_obj_set_flex_grow(mid, 1);
  lv_obj_set_height(mid, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(mid, 1, 0);
  lv_obj_remove_flag(mid, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* t = lv_label_create(mid);   // inherits the row's text colour (black when focused)
  lv_label_set_text(t, title ? title : "");
  lv_obj_set_width(t, lv_pct(100));
  one_line(t);
  lv_obj_t* d = label(mid, detail, font_small, color::text_dim);
  lv_obj_set_width(d, lv_pct(100));
  one_line(d);
  paint_label(d, 166);
  if (!detail || !*detail) lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* v = label(r, value, font_small, color::text_dim);
  lv_obj_set_style_max_width(v, 120, 0);   // clipped to one line (LONG_DOT needs a fixed width)
  lv_obj_set_height(v, lv_font_get_line_height(font_small));
  paint_label(v, 166);
  if (!value || !*value) lv_obj_add_flag(v, LV_OBJ_FLAG_HIDDEN);

  if (on_click) lv_obj_add_event_cb(r, on_click, LV_EVENT_CLICKED, user);
  lv_obj_set_user_data(r, user);
  focus_surface(r);
  return r;
}

static void set_part(lv_obj_t* l, const char* s) {
  if (!l) return;
  lv_label_set_text(l, s ? s : "");
  if (s && *s) lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
}
void row_set_title(lv_obj_t* r, const char* s) { lv_label_set_text(lv_obj_get_child(lv_obj_get_child(r, 1), 0), s ? s : ""); }
void row_set_detail(lv_obj_t* r, const char* s) { set_part(lv_obj_get_child(lv_obj_get_child(r, 1), 1), s); }
void row_set_value(lv_obj_t* r, const char* s) { set_part(lv_obj_get_child(r, 2), s); }

lv_obj_t* row_nav(lv_obj_t* list, const char* icon, const char* title, const char* detail,
                  const char* value, lv_event_cb_t on_click, void* user) {
  lv_obj_t* r = row(list, icon, title, detail, value, on_click, user);
  lv_obj_t* c = label(r, LV_SYMBOL_RIGHT, font_small, color::text_faint);
  paint_label(c, 166);
  sync_paint(r);
  return r;
}

lv_obj_t* row_avatar(lv_obj_t* list, const char* name, const char* detail, const char* value,
                     lv_event_cb_t on_click, void* user) {
  lv_obj_t* r = row(list, nullptr, name, detail, value, on_click, user);
  lv_obj_t* a = avatar(r, name, 28);
  lv_obj_move_to_index(a, 0);
  lv_obj_delete(lv_obj_get_child(r, 1));   // the unused icon label; keeps [0] avatar, [1] text, [2] value
  sync_paint(r);
  return r;
}

static void flip_switch_cb(lv_event_t* e) {
  lv_obj_t* r = (lv_obj_t*)lv_event_get_current_target(e);
  lv_obj_t* sw = lv_obj_get_child(r, -1);
  if (lv_obj_has_state(sw, LV_STATE_CHECKED)) lv_obj_remove_state(sw, LV_STATE_CHECKED);
  else lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_send_event(sw, LV_EVENT_VALUE_CHANGED, nullptr);
}

lv_obj_t* row_switch(lv_obj_t* list, const char* icon, const char* title, const char* detail, bool on,
                     lv_event_cb_t cb, void* user) {
  lv_obj_t* r = row(list, icon, title, detail, nullptr, nullptr, user);
  lv_obj_t* sw = lv_switch_create(r);
  lv_obj_remove_style_all(sw);
  lv_obj_set_size(sw, 34, 20);
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(sw, color::line, 0);
  lv_obj_set_style_bg_color(sw, color::text_faint, ON_FOCUS);
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sw, color::accent, LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sw, color::on_accent, LV_PART_INDICATOR | LV_STATE_CHECKED | ON_FOCUS);
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, color::text, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, color::on_accent, LV_PART_KNOB | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sw, color::accent, LV_PART_KNOB | LV_STATE_CHECKED | ON_FOCUS);
  lv_obj_set_style_pad_all(sw, -3, LV_PART_KNOB);
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_remove_flag(sw, LV_OBJ_FLAG_CLICKABLE);   // the row takes the tap, so touch and trackball agree
  lv_obj_add_event_cb(r, flip_switch_cb, LV_EVENT_CLICKED, nullptr);
  if (cb) lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, user);
  sync_paint(r);
  return sw;
}

lv_obj_t* toggle(lv_obj_t* parent, const char* text, bool on, lv_event_cb_t cb, void* user) {
  return row_switch(parent, nullptr, text, nullptr, on, cb, user);
}

lv_obj_t* kv_row(lv_obj_t* list, const char* key, const char* value) {
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_min_height(r, 28, 0);
  lv_obj_set_style_pad_hor(r, inset(list), 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, SP3, 0);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
  label(r, key, font_body, color::text_dim);
  lv_obj_t* v = label(r, value, font_body, color::text);
  lv_obj_set_flex_grow(v, 1);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
  one_line(v);
  return v;
}

lv_obj_t* section(lv_obj_t* list, const char* title) {
  char up[64];
  upper_utf8(title, up, sizeof up);
  lv_obj_t* l = label(list, up, font_small_strong, color::text_faint);
  lv_obj_set_style_text_letter_space(l, 1, 0);
  lv_obj_set_style_pad_top(l, SP3, 0);
  lv_obj_set_style_pad_bottom(l, SP1, 0);
  lv_obj_set_style_pad_left(l, inset(list), 0);
  return l;
}

// ---------------- controls ----------------
static lv_obj_t* base_button(lv_obj_t* parent, lv_event_cb_t cb, void* user) {
  init_styles();
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_add_style(b, &st_btn, 0);
  lv_obj_add_style(b, &st_btn_press, LV_STATE_PRESSED);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  return b;
}
static void finish_button(lv_obj_t* b) {
  lv_obj_add_style(b, &st_btn_focus, LV_STATE_FOCUSED);   // last, so focus wins over primary/danger
  lv_obj_set_width(b, LV_SIZE_CONTENT);
  lv_group_add_obj(group(), b);
}

lv_obj_t* button(lv_obj_t* parent, const char* text, bool primary, lv_event_cb_t cb, void* user) {
  lv_obj_t* b = base_button(parent, cb, user);
  if (primary) lv_obj_add_style(b, &st_btn_primary, 0);
  lv_obj_center(lv_label_create(b));
  lv_label_set_text(lv_obj_get_child(b, 0), text);
  finish_button(b);
  return b;
}

lv_obj_t* danger_button(lv_obj_t* parent, const char* text, lv_event_cb_t cb, void* user) {
  lv_obj_t* b = button(parent, text, false, cb, user);
  lv_obj_set_style_text_color(b, color::danger, 0);
  lv_obj_set_style_text_color(b, color::on_accent, LV_STATE_FOCUSED);
  return b;
}

lv_obj_t* icon_button(lv_obj_t* parent, const char* icon, lv_event_cb_t cb, void* user) {
  lv_obj_t* b = base_button(parent, cb, user);
  lv_obj_set_style_pad_hor(b, 0, 0);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, icon);
  lv_obj_set_style_text_font(l, font_body, 0);
  lv_obj_center(l);
  finish_button(b);
  lv_obj_set_width(b, 32);
  return b;
}

lv_obj_t* card(lv_obj_t* parent) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(c, color::surface, 0);
  lv_obj_set_style_radius(c, 8, 0);
  lv_obj_set_style_pad_all(c, SP3, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

lv_obj_t* stat(lv_obj_t* parent, const char* caption, const char* value) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* v = label(box, value, font_display, color::text);
  lv_obj_t* c = label(box, caption, font_small, color::text_dim);
  lv_obj_set_style_pad_top(c, -2, 0);
  return v;
}

lv_obj_t* textarea(lv_obj_t* parent, const char* placeholder, bool one_line) {
  lv_obj_t* ta = lv_textarea_create(parent);   // styled by the theme (theme_apply_cb)
  lv_textarea_set_placeholder_text(ta, placeholder);
  lv_textarea_set_one_line(ta, one_line);
  lv_obj_set_width(ta, lv_pct(100));
  lv_obj_set_style_text_color(ta, color::text_faint, LV_PART_TEXTAREA_PLACEHOLDER);
  lv_group_add_obj(group(), ta);
  return ta;
}

lv_obj_t* empty_state(lv_obj_t* parent, const char* icon, const char* title, const char* hint) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, lv_pct(100), lv_pct(100));
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(box, 6, 0);
  lv_obj_set_style_pad_bottom(box, SP2, 0);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  if (icon && *icon) {
    lv_obj_t* i = label(box, icon, font_display, color::text_faint);
    lv_obj_set_style_pad_bottom(i, SP1, 0);
  }
  label(box, title, font_body_strong, color::text);
  if (hint && *hint) {
    lv_obj_t* h = label(box, hint, font_small, color::text_dim);
    lv_obj_set_width(h, lv_pct(80));
    lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(h, 2, 0);
  }
  return box;
}

// ---------------- tabs ----------------
static int tabs_count(lv_obj_t* t) { return (int)lv_obj_get_child_count(t); }

int tabs_active(lv_obj_t* t) {
  for (int i = 0; i < tabs_count(t); i++)
    if (lv_obj_has_state(lv_obj_get_child(t, i), LV_STATE_CHECKED)) return i;
  return 0;
}

void tabs_set(lv_obj_t* t, int idx) {
  for (int i = 0; i < tabs_count(t); i++) {
    lv_obj_t* s = lv_obj_get_child(t, i);
    if (i == idx) lv_obj_add_state(s, LV_STATE_CHECKED);
    else lv_obj_remove_state(s, LV_STATE_CHECKED);
  }
}

static void tabs_pick(lv_obj_t* t, int idx) {
  if (idx == tabs_active(t)) return;
  tabs_set(t, idx);
  lv_obj_send_event(t, LV_EVENT_VALUE_CHANGED, nullptr);
}

static void tabs_key_cb(lv_event_t* e) {
  lv_obj_t* t = (lv_obj_t*)lv_event_get_current_target(e);
  uint32_t k = lv_event_get_key(e);
  if (k == LV_KEY_RIGHT && tabs_count(t)) tabs_pick(t, (tabs_active(t) + 1) % tabs_count(t));
}
static void tabs_click_cb(lv_event_t* e) {   // keypad Enter on the strip
  lv_indev_t* in = lv_indev_active();
  if (in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) return;
  lv_obj_t* t = (lv_obj_t*)lv_event_get_current_target(e);
  if (tabs_count(t)) tabs_pick(t, (tabs_active(t) + 1) % tabs_count(t));
}
static void segment_click_cb(lv_event_t* e) {   // touch on a segment
  lv_obj_t* s = (lv_obj_t*)lv_event_get_current_target(e);
  lv_obj_t* t = lv_obj_get_parent(s);
  if (lv_obj_get_group(t)) lv_group_focus_obj(t);
  tabs_pick(t, (int)lv_obj_get_index(s));
}

lv_obj_t* tabs(lv_obj_t* parent, const char* const* labels, int count, int active, lv_event_cb_t cb, void* user) {
  lv_obj_t* t = lv_obj_create(parent);
  lv_obj_remove_style_all(t);
  lv_obj_set_size(t, lv_pct(100), TAP + 4);
  lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(t, color::surface, 0);
  lv_obj_set_style_radius(t, 8, 0);
  lv_obj_set_style_pad_all(t, 2, 0);
  lv_obj_set_style_pad_column(t, 2, 0);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_ROW);
  lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < count; i++) {
    lv_obj_t* s = lv_obj_create(t);
    lv_obj_remove_style_all(s);
    lv_obj_set_size(s, LV_SIZE_CONTENT, lv_pct(100));
    lv_obj_set_style_pad_hor(s, 6, 0);
    lv_obj_set_flex_grow(s, 1);   // free space shared out, so long labels keep their room
    lv_obj_set_style_radius(s, 6, 0);
    lv_obj_set_style_text_color(s, color::text_dim, 0);
    lv_obj_set_style_text_font(s, font_small_strong, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s, color::surface2, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(s, color::text, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s, color::accent, LV_STATE_CHECKED | ON_FOCUS);
    lv_obj_set_style_text_color(s, color::on_accent, LV_STATE_CHECKED | ON_FOCUS);
    lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s, segment_click_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* l = lv_label_create(s);
    lv_label_set_text(l, labels[i]);
    lv_obj_center(l);
  }
  tabs_set(t, active);
  lv_obj_add_event_cb(t, tabs_key_cb, LV_EVENT_KEY, nullptr);
  lv_obj_add_event_cb(t, tabs_click_cb, LV_EVENT_CLICKED, nullptr);
  if (cb) lv_obj_add_event_cb(t, cb, LV_EVENT_VALUE_CHANGED, user);
  focus_surface(t);
  return t;
}

// ---------------- chips, badges, progress, spinner ----------------
lv_obj_t* chip(lv_obj_t* parent, const char* text, Tone tone) {
  lv_obj_t* c = lv_label_create(parent);
  lv_label_set_text(c, text);
  lv_obj_set_style_text_font(c, font_small_strong, 0);
  lv_obj_set_style_radius(c, 4, 0);
  lv_obj_set_style_pad_hor(c, 6, 0);
  lv_obj_set_style_pad_ver(c, 2, 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_color_t bg = color::surface2, fg = color::text_dim;
  switch (tone) {
    case Tone::Accent: bg = color::accent; fg = color::on_accent; break;
    case Tone::Ok: fg = color::ok; break;
    case Tone::Warn: fg = color::warn; break;
    case Tone::Danger: fg = color::danger; break;
    case Tone::Info: fg = color::info; break;
    default: break;
  }
  lv_obj_set_style_bg_color(c, bg, 0);
  lv_obj_set_style_text_color(c, fg, 0);
  lv_obj_set_style_bg_color(c, color::on_accent, ON_FOCUS);
  lv_obj_set_style_text_color(c, tone == Tone::Accent ? color::accent : color::text, ON_FOCUS);
  return c;
}

void count_badge_set(lv_obj_t* b, int n) {
  char s[8];
  if (n > 99) snprintf(s, sizeof s, "99+");
  else snprintf(s, sizeof s, "%d", n);
  lv_label_set_text(b, s);
  if (n > 0) lv_obj_remove_flag(b, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* count_badge(lv_obj_t* parent, int n) {
  init_styles();
  lv_obj_t* b = lv_label_create(parent);
  lv_obj_add_style(b, &st_badge, 0);
  lv_obj_add_style(b, &st_badge_paint, ON_FOCUS);
  count_badge_set(b, n);
  return b;
}

lv_obj_t* progress(lv_obj_t* parent, int value) {
  lv_obj_t* b = lv_bar_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), 4);
  lv_obj_set_style_radius(b, 2, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, color::surface2, 0);
  lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(b, color::accent, LV_PART_INDICATOR);
  lv_bar_set_range(b, 0, 100);
  lv_bar_set_value(b, value, LV_ANIM_OFF);
  return b;
}

lv_obj_t* spinner(lv_obj_t* parent, int size) {
  lv_obj_t* s = lv_spinner_create(parent);
  lv_spinner_set_anim_params(s, 900, 240);
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, size, size);
  int w = size >= 28 ? 3 : 2;
  lv_obj_set_style_arc_width(s, w, 0);
  lv_obj_set_style_arc_color(s, color::surface2, 0);
  lv_obj_set_style_arc_width(s, w, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(s, color::accent, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(s, true, LV_PART_INDICATOR);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_CLICKABLE);
  return s;
}

lv_obj_t* loading(lv_obj_t* parent, const char* text) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, lv_pct(100), lv_pct(100));
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(box, SP3, 0);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  spinner(box, 24);
  if (text && *text) label(box, text, font_small, color::text_dim);
  return box;
}

// ---------------- stepper ----------------
struct Stepper { int value, min, max, step; char fmt[16]; lv_obj_t *val, *bar; };

static void stepper_render(lv_obj_t* st) {
  Stepper* s = (Stepper*)lv_obj_get_user_data(st);
  char buf[32];
  snprintf(buf, sizeof buf, s->fmt, s->value);
  lv_label_set_text(s->val, buf);
  if (s->bar) lv_bar_set_value(s->bar, s->max > s->min ? (s->value - s->min) * 100 / (s->max - s->min) : 0, LV_ANIM_OFF);
}

static void stepper_btn_cb(lv_event_t* e) {
  lv_obj_t* st = (lv_obj_t*)lv_event_get_user_data(e);
  Stepper* s = (Stepper*)lv_obj_get_user_data(st);
  int dir = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t*)lv_event_get_current_target(e));
  int v = s->value + dir * s->step;
  if (v < s->min) v = s->min;
  if (v > s->max) v = s->max;
  if (v == s->value) return;
  s->value = v;
  stepper_render(st);
  lv_obj_send_event(st, LV_EVENT_VALUE_CHANGED, nullptr);
}

static void stepper_free_cb(lv_event_t* e) {
  free(lv_obj_get_user_data((lv_obj_t*)lv_event_get_current_target(e)));
}

lv_obj_t* stepper(lv_obj_t* list, const char* title, int value, int min, int max, int step, const char* fmt,
                  lv_event_cb_t cb, void* user, bool with_bar) {
  lv_obj_t* st = lv_obj_create(list);
  lv_obj_remove_style_all(st);
  lv_obj_set_size(st, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_left(st, inset(list), 0);
  lv_obj_set_style_pad_right(st, inset(list) ? SP1 : 0, 0);
  lv_obj_set_style_pad_ver(st, SP1, 0);
  lv_obj_set_flex_flow(st, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(st, SP1, 0);
  lv_obj_remove_flag(st, LV_OBJ_FLAG_SCROLLABLE);
  Stepper* s = (Stepper*)calloc(1, sizeof(Stepper));
  s->value = value; s->min = min; s->max = max; s->step = step > 0 ? step : 1;
  snprintf(s->fmt, sizeof s->fmt, "%s", fmt && *fmt ? fmt : "%d");
  lv_obj_set_user_data(st, s);
  lv_obj_add_event_cb(st, stepper_free_cb, LV_EVENT_DELETE, nullptr);

  lv_obj_t* top = lv_obj_create(st);
  lv_obj_remove_style_all(top);
  lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(top, SP1, 0);
  lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* t = label(top, title, font_body, color::text);
  lv_obj_set_flex_grow(t, 1);
  one_line(t);
  lv_obj_t* minus = icon_button(top, LV_SYMBOL_MINUS, stepper_btn_cb, st);
  lv_obj_set_user_data(minus, (void*)(intptr_t)-1);
  s->val = label(top, "", font_body_strong, color::text);
  lv_obj_set_width(s->val, 64);
  lv_obj_set_style_text_align(s->val, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* plus = icon_button(top, LV_SYMBOL_PLUS, stepper_btn_cb, st);
  lv_obj_set_user_data(plus, (void*)(intptr_t)1);
  for (lv_obj_t* b : {minus, plus}) {
    lv_obj_add_event_cb(b, stepper_btn_cb, LV_EVENT_LONG_PRESSED_REPEAT, st);
  }
  if (with_bar) s->bar = progress(st, 0);
  stepper_render(st);
  if (cb) lv_obj_add_event_cb(st, cb, LV_EVENT_VALUE_CHANGED, user);
  return st;
}

int stepper_value(lv_obj_t* st) { return ((Stepper*)lv_obj_get_user_data(st))->value; }
void stepper_set(lv_obj_t* st, int v) {
  Stepper* s = (Stepper*)lv_obj_get_user_data(st);
  s->value = v < s->min ? s->min : v > s->max ? s->max : v;
  stepper_render(st);
}

// ---------------- composer ----------------
struct Composer { SendFn fn; void* user; int max_bytes; lv_obj_t *ta, *count; };

static void composer_count(Composer* c) {
  int n = (int)strlen(lv_textarea_get_text(c->ta));
  if (c->max_bytes <= 0 || n < c->max_bytes * 3 / 4) {
    lv_obj_add_flag(c->count, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  char buf[16];
  snprintf(buf, sizeof buf, "%d", c->max_bytes - n);
  lv_label_set_text(c->count, buf);
  lv_obj_set_style_text_color(c->count, n > c->max_bytes ? color::danger : color::text_faint, 0);
  lv_obj_remove_flag(c->count, LV_OBJ_FLAG_HIDDEN);
}

static void composer_send(Composer* c) {
  const char* txt = lv_textarea_get_text(c->ta);
  if (!*txt) return;
  if (c->max_bytes > 0 && (int)strlen(txt) > c->max_bytes) {
    toast("Message trop long", Toast::Warn);
    return;
  }
  lv_obj_t* ta = c->ta;   // on_send may leave the screen, which frees c and ta
  if (c->fn && c->fn(txt, c->user) && lv_obj_is_valid(ta)) lv_textarea_set_text(ta, "");
}

static void composer_key_cb(lv_event_t* e) {
  Composer* c = (Composer*)lv_event_get_user_data(e);
  if (lv_event_get_key(e) == LV_KEY_ENTER) {   // Enter sends instead of inserting a line break
    lv_event_stop_processing(e);
    composer_send(c);
  }
}
static void composer_changed_cb(lv_event_t* e) { composer_count((Composer*)lv_event_get_user_data(e)); }
static void composer_send_cb(lv_event_t* e) { composer_send((Composer*)lv_event_get_user_data(e)); }
static void composer_pick_cb(const char* emoji, void* ctx) {
  lv_obj_t* ta = (lv_obj_t*)ctx;
  if (emoji) lv_textarea_add_text(ta, emoji);
  lv_group_focus_obj(ta);
}
static void composer_emoji_cb(lv_event_t* e) {
  emoji_picker(composer_pick_cb, ((Composer*)lv_event_get_user_data(e))->ta);
}
static void composer_free_cb(lv_event_t* e) { free(lv_event_get_user_data(e)); }

lv_obj_t* composer(lv_obj_t* parent, const char* placeholder, int max_lines, int max_bytes, SendFn on_send,
                   void* user) {
  Composer* c = (Composer*)calloc(1, sizeof(Composer));
  c->fn = on_send; c->user = user; c->max_bytes = max_bytes;
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(box, SP2, 0);
  lv_obj_set_style_pad_ver(box, 6, 0);
  lv_obj_set_style_pad_column(box, 6, 0);
  lv_obj_set_style_border_side(box, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(box, 1, 0);
  lv_obj_set_style_border_color(box, color::surface2, 0);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* ta = lv_textarea_create(box);
  c->ta = ta;
  lv_textarea_set_placeholder_text(ta, placeholder);
  lv_obj_set_flex_grow(ta, 1);
  lv_obj_set_height(ta, LV_SIZE_CONTENT);
  int lh = lv_font_get_line_height(font_body);
  lv_obj_set_style_max_height(ta, (max_lines < 1 ? 1 : max_lines) * (lh + 2) + 16, 0);
  lv_obj_set_style_min_height(ta, 32, 0);
  lv_obj_set_style_pad_ver(ta, 6, 0);
  lv_obj_set_style_text_line_space(ta, 2, 0);
  lv_obj_set_style_text_color(ta, color::text_faint, LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_add_event_cb(ta, composer_key_cb, (lv_event_code_t)(LV_EVENT_KEY | LV_EVENT_PREPROCESS), c);
  lv_obj_add_event_cb(ta, composer_changed_cb, LV_EVENT_VALUE_CHANGED, c);
  lv_obj_add_event_cb(ta, composer_free_cb, LV_EVENT_DELETE, c);
  lv_group_add_obj(group(), ta);

  c->count = label(ta, "", font_small, color::text_faint);
  lv_obj_add_flag(c->count, LV_OBJ_FLAG_FLOATING);
  lv_obj_align(c->count, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_add_flag(c->count, LV_OBJ_FLAG_HIDDEN);

  icon_button(box, icon::SMILE, composer_emoji_cb, c);
  lv_obj_t* send = icon_button(box, icon::SEND, composer_send_cb, c);
  lv_obj_set_style_bg_color(send, color::text, 0);
  lv_obj_set_style_text_color(send, color::bg, 0);
  lv_obj_set_style_bg_color(send, color::accent, LV_STATE_FOCUSED);
  lv_obj_set_style_text_color(send, color::on_accent, LV_STATE_FOCUSED);
  return ta;
}

// ---------------- glyphs ----------------
int snr_bars(float snr) { return snr >= 6 ? 4 : snr >= 2 ? 3 : snr >= -3 ? 2 : snr >= -8 ? 1 : 0; }
int rssi_bars(int rssi) { return rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : rssi >= -85 ? 1 : 0; }

static void fill(lv_layer_t* layer, int x1, int y1, int x2, int y2, lv_color_t c, lv_opa_t opa, int radius = 0) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = c;
  d.bg_opa = opa;
  d.radius = radius;
  lv_area_t a = {(int32_t)x1, (int32_t)y1, (int32_t)x2, (int32_t)y2};
  lv_draw_rect(layer, &d, &a);
}

static void signal_draw_cb(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  int bars = (int)(intptr_t)lv_obj_get_user_data(o);
  lv_color_t c = lv_obj_get_style_text_color(o, 0);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  for (int i = 0; i < 4; i++) {
    int h = 3 + i * 3;
    int x = a.x1 + i * 3;
    fill(layer, x, a.y2 - h + 1, x + 1, a.y2, c, i < bars ? LV_OPA_COVER : LV_OPA_30);
  }
}

lv_obj_t* signal_glyph(lv_obj_t* parent, int bars) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, 11, 12);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_style(o, &st_paint, ON_FOCUS);
  lv_obj_set_user_data(o, (void*)(intptr_t)bars);
  lv_obj_add_event_cb(o, signal_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}
void signal_glyph_set(lv_obj_t* o, int bars) {
  if ((int)(intptr_t)lv_obj_get_user_data(o) == bars) return;
  lv_obj_set_user_data(o, (void*)(intptr_t)bars);
  lv_obj_invalidate(o);
}

static void battery_draw_cb(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  int v = (int)(intptr_t)lv_obj_get_user_data(o);
  int pct = v & 0xFF;
  bool charging = v & 0x100;
  lv_color_t c = lv_obj_get_style_text_color(o, 0);
  lv_color_t f = pct <= 10 && !charging ? color::danger : charging ? color::ok : c;
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  int x1 = a.x1, y1 = a.y1, x2 = a.x2 - 2, y2 = a.y2;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_opa = LV_OPA_TRANSP;
  d.border_color = c;
  d.border_opa = LV_OPA_60;
  d.border_width = 1;
  d.radius = 2;
  lv_area_t body = {x1, y1, x2, y2};
  lv_draw_rect(layer, &d, &body);
  fill(layer, x2 + 1, y1 + 3, x2 + 2, y2 - 3, c, LV_OPA_60);
  int inner = (x2 - 2) - (x1 + 2) + 1;
  int w = (inner * pct + 50) / 100;
  if (pct > 0 && w < 1) w = 1;
  if (w > 0) fill(layer, x1 + 2, y1 + 2, x1 + 1 + w, y2 - 2, f, LV_OPA_COVER, 1);
}

lv_obj_t* battery_glyph(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, 22, 11);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_color(o, color::text, 0);
  lv_obj_add_style(o, &st_paint, ON_FOCUS);
  lv_obj_add_event_cb(o, battery_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}
void battery_glyph_set(lv_obj_t* o, int pct, bool charging) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  intptr_t v = pct | (charging ? 0x100 : 0);
  if ((intptr_t)lv_obj_get_user_data(o) == v) return;
  lv_obj_set_user_data(o, (void*)v);
  lv_obj_invalidate(o);
}

// Muted hues that never read as the focus colour: pastel on dark, deep on white.
static const uint32_t k_avatar[] = {0xF5A3A3, 0xF6B77A, 0xA7E3B4, 0x93C5FD, 0xC4B5FD,
                                    0xF0ABD3, 0x8FDBD6, 0xD4D99A, 0xE2C2A4, 0xB9C3D6};
static const uint32_t k_avatar_light[] = {0x9F2F2F, 0x8A4B0F, 0x1F6B39, 0x1D4ED8, 0x5B3FC4,
                                          0x9D2A6E, 0x0F6B66, 0x5C6113, 0x74482A, 0x3F4C6B};

lv_color_t avatar_color(const char* name) {
  uint32_t i = name_hash(name) % (sizeof k_avatar / sizeof k_avatar[0]);
  return lv_color_hex(shown_canvas().light ? k_avatar_light[i] : k_avatar[i]);
}

lv_obj_t* avatar(lv_obj_t* parent, const char* name, int size) {
  lv_obj_t* a = lv_obj_create(parent);
  lv_obj_remove_style_all(a);
  lv_obj_set_size(a, size, size);
  lv_obj_set_style_radius(a, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(a, avatar_color(name), 0);
  lv_obj_set_style_outline_width(a, 2, ON_FOCUS);   // keeps the circle crisp on a yellow row
  lv_obj_set_style_outline_color(a, color::on_accent, ON_FOCUS);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_SCROLLABLE);
  char ini[9];
  initials(name, ini);
  lv_obj_t* l = label(a, ini, size >= 40 ? font_title : size >= 32 ? font_body_strong : font_small_strong,
                      color::bg);
  lv_obj_center(l);
  return a;
}

// The favicon's geometry on a 64 grid: two parallel strokes, clipped to a 38 px square at (13,13).
static void chirp_draw_cb(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  float s = (a.x2 - a.x1 + 1) / 64.0f;
  lv_area_t clip = {a.x1 + (int32_t)(13 * s + 0.5f), a.y1 + (int32_t)(13 * s + 0.5f),
                    a.x1 + (int32_t)(51 * s + 0.5f) - 1, a.y1 + (int32_t)(51 * s + 0.5f) - 1};
  lv_area_t saved = layer->_clip_area;
  if (!lv_area_intersect(&layer->_clip_area, &saved, &clip)) { layer->_clip_area = saved; return; }
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = lv_obj_get_style_text_color(o, 0);
  d.width = (int32_t)(8 * s + 0.5f);
  const float seg[2][4] = {{7, 42, 39, 10}, {29, 58, 61, 26}};
  for (auto& g : seg) {
    d.p1.x = a.x1 + g[0] * s; d.p1.y = a.y1 + g[1] * s;
    d.p2.x = a.x1 + g[2] * s; d.p2.y = a.y1 + g[3] * s;
    lv_draw_line(layer, &d);
  }
  layer->_clip_area = saved;
}

lv_obj_t* chirp_mark(lv_obj_t* parent, int size, bool on_black) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, size, size);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_color(o, color::accent, 0);
  if (on_black) {
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0);
    lv_obj_set_style_radius(o, size * 14 / 64, 0);
  }
  lv_obj_add_event_cb(o, chirp_draw_cb, LV_EVENT_DRAW_MAIN_END, nullptr);
  return o;
}

lv_obj_t* qr(lv_obj_t* parent, const char* text, int size) {
  int margin = size >= 120 ? 8 : 6;
  lv_obj_t* frame = lv_obj_create(parent);
  lv_obj_remove_style_all(frame);
  lv_obj_set_size(frame, size, size);
  lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(frame, color::paper, 0);
  lv_obj_set_style_radius(frame, 6, 0);
  lv_obj_remove_flag(frame, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* q = lv_qrcode_create(frame);
  lv_qrcode_set_size(q, size - 2 * margin);
  lv_qrcode_set_dark_color(q, lv_color_black());
  lv_qrcode_set_light_color(q, color::paper);
  lv_qrcode_update(q, text, strlen(text));
  lv_obj_center(q);
  return q;
}
}  // namespace ui
