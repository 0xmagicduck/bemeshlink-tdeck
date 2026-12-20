// Design tokens and shared widgets ("Chirp": zinc, black, Belgian yellow).
#include "ui.h"

namespace ui {
namespace color {
const lv_color_t bg = lv_color_hex(0x09090B);
const lv_color_t surface = lv_color_hex(0x18181B);
const lv_color_t surface2 = lv_color_hex(0x27272A);
const lv_color_t line = lv_color_hex(0x3F3F46);
const lv_color_t text = lv_color_hex(0xFAFAFA);
const lv_color_t text_dim = lv_color_hex(0xA1A1AA);
const lv_color_t text_faint = lv_color_hex(0x71717A);
const lv_color_t accent = lv_color_hex(0xFDDA24);
const lv_color_t on_accent = lv_color_hex(0x09090B);
const lv_color_t ok = lv_color_hex(0x4ADE80);
const lv_color_t warn = lv_color_hex(0xFBBF24);
const lv_color_t danger = lv_color_hex(0xEF3340);
const lv_color_t info = lv_color_hex(0x7DD3FC);
}  // namespace color

const lv_font_t* font_small = &lv_font_montserrat_12;
const lv_font_t* font_body = &lv_font_montserrat_14;
const lv_font_t* font_title = &lv_font_montserrat_18;
const lv_font_t* font_display = &lv_font_montserrat_28;
const lv_font_t* font_mono = &lv_font_unscii_8;

static void style_focus(lv_obj_t* o) {
  lv_obj_set_style_outline_width(o, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(o, color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_pad(o, 0, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_bg_color(o, color::surface2, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(o, color::surface2, LV_STATE_PRESSED);
}

static void back_cb(lv_event_t*) { back(); }

lv_obj_t* header(lv_obj_t* root, const char* title, const char* right) {
  lv_obj_t* h = lv_obj_create(root);
  lv_obj_remove_style_all(h);
  lv_obj_set_size(h, lv_pct(100), 30);
  lv_obj_set_style_pad_hor(h, 6, 0);
  lv_obj_set_flex_flow(h, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(h, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(h, 6, 0);
  lv_obj_set_style_border_side(h, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(h, 1, 0);
  lv_obj_set_style_border_color(h, color::line, 0);

  lv_obj_t* b = lv_button_create(h);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, 26, 26);
  lv_obj_set_style_radius(b, 6, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(b, color::surface2, LV_STATE_PRESSED);
  lv_obj_add_event_cb(b, back_cb, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* chev = lv_label_create(b);
  lv_label_set_text(chev, LV_SYMBOL_LEFT);
  lv_obj_set_style_text_color(chev, color::text_dim, 0);
  lv_obj_center(chev);

  lv_obj_t* t = lv_label_create(h);
  lv_label_set_text(t, title);
  lv_obj_set_style_text_font(t, font_title, 0);
  lv_obj_set_style_text_color(t, color::text, 0);
  lv_obj_set_flex_grow(t, 1);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);

  if (right) {
    lv_obj_t* r = lv_label_create(h);
    lv_label_set_text(r, right);
    lv_obj_set_style_text_font(r, font_small, 0);
    lv_obj_set_style_text_color(r, color::text_dim, 0);
  }
  return h;
}

lv_obj_t* column(lv_obj_t* root) {
  lv_obj_t* c = lv_obj_create(root);
  lv_obj_remove_style_all(c);
  lv_obj_set_width(c, lv_pct(100));
  lv_obj_set_flex_grow(c, 1);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(c, 6, 0);
  lv_obj_set_style_pad_row(c, 4, 0);
  lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  return c;
}

lv_obj_t* row(lv_obj_t* list, const char* icon, const char* title, const char* detail,
              const char* value, lv_event_cb_t on_click, void* user) {
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_min_height(r, 34, 0);
  lv_obj_set_style_pad_hor(r, 8, 0);
  lv_obj_set_style_pad_ver(r, 5, 0);
  lv_obj_set_style_radius(r, 8, 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(r, color::surface, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 8, 0);
  style_focus(r);
  lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  if (icon) {
    lv_obj_t* i = lv_label_create(r);
    lv_label_set_text(i, icon);
    lv_obj_set_style_text_color(i, color::accent, 0);
    lv_obj_set_width(i, 18);
  }
  lv_obj_t* mid = lv_obj_create(r);
  lv_obj_remove_style_all(mid);
  lv_obj_set_flex_grow(mid, 1);
  lv_obj_set_height(mid, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(mid, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* t = lv_label_create(mid);
  lv_label_set_text(t, title ? title : "");
  lv_obj_set_width(t, lv_pct(100));
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_color(t, color::text, 0);
  if (detail && *detail) {
    lv_obj_t* d = lv_label_create(mid);
    lv_label_set_text(d, detail);
    lv_obj_set_width(d, lv_pct(100));
    lv_label_set_long_mode(d, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(d, font_small, 0);
    lv_obj_set_style_text_color(d, color::text_dim, 0);
  }
  if (value && *value) {
    lv_obj_t* v = lv_label_create(r);
    lv_label_set_text(v, value);
    lv_obj_set_style_text_font(v, font_small, 0);
    lv_obj_set_style_text_color(v, color::text_dim, 0);
  }
  if (on_click) lv_obj_add_event_cb(r, on_click, LV_EVENT_CLICKED, user);
  lv_obj_set_user_data(r, user);
  lv_group_add_obj(group(), r);
  return r;
}

lv_obj_t* section(lv_obj_t* list, const char* title) {
  lv_obj_t* l = lv_label_create(list);
  lv_label_set_text(l, title);
  lv_obj_set_style_text_font(l, font_small, 0);
  lv_obj_set_style_text_color(l, color::text_faint, 0);
  lv_obj_set_style_pad_top(l, 6, 0);
  lv_obj_set_style_pad_left(l, 4, 0);
  return l;
}

lv_obj_t* button(lv_obj_t* parent, const char* label, bool primary, lv_event_cb_t cb, void* user) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_height(b, 32);
  lv_obj_set_style_pad_hor(b, 14, 0);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, primary ? color::accent : color::surface2, 0);
  lv_obj_set_style_outline_width(b, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(b, primary ? color::text : color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_pad(b, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_transform_scale(b, 245, LV_STATE_PRESSED);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, label);
  lv_obj_set_style_text_color(l, primary ? color::on_accent : color::text, 0);
  lv_obj_center(l);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  lv_group_add_obj(group(), b);
  return b;
}

lv_obj_t* card(lv_obj_t* parent) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(c, color::surface, 0);
  lv_obj_set_style_radius(c, 10, 0);
  lv_obj_set_style_pad_all(c, 8, 0);
  lv_obj_set_style_border_width(c, 1, 0);
  lv_obj_set_style_border_color(c, color::line, 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

lv_obj_t* stat(lv_obj_t* parent, const char* caption, const char* value) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_t* v = lv_label_create(box);
  lv_label_set_text(v, value);
  lv_obj_set_style_text_font(v, font_display, 0);
  lv_obj_set_style_text_color(v, color::text, 0);
  lv_obj_t* c = lv_label_create(box);
  lv_label_set_text(c, caption);
  lv_obj_set_style_text_font(c, font_small, 0);
  lv_obj_set_style_text_color(c, color::text_dim, 0);
  return v;
}

lv_obj_t* textarea(lv_obj_t* parent, const char* placeholder, bool one_line) {
  lv_obj_t* ta = lv_textarea_create(parent);
  lv_textarea_set_placeholder_text(ta, placeholder);
  lv_textarea_set_one_line(ta, one_line);
  lv_obj_set_width(ta, lv_pct(100));
  lv_obj_set_style_bg_color(ta, color::surface, 0);
  lv_obj_set_style_border_color(ta, color::line, 0);
  lv_obj_set_style_border_color(ta, color::accent, LV_STATE_FOCUSED);
  lv_obj_set_style_text_color(ta, color::text, 0);
  lv_obj_set_style_radius(ta, 8, 0);
  lv_obj_set_style_text_color(ta, color::text_faint, LV_PART_TEXTAREA_PLACEHOLDER);
  lv_group_add_obj(group(), ta);
  return ta;
}

lv_obj_t* toggle(lv_obj_t* parent, const char* label, bool on, lv_event_cb_t cb, void* user) {
  lv_obj_t* r = row(parent, nullptr, label, nullptr, nullptr, nullptr, user);
  lv_obj_t* sw = lv_switch_create(r);
  lv_obj_set_size(sw, 36, 20);
  lv_obj_set_style_bg_color(sw, color::surface2, 0);
  lv_obj_set_style_bg_color(sw, color::accent, LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sw, color::text, LV_PART_KNOB);
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_remove_flag(sw, LV_OBJ_FLAG_CLICK_FOCUSABLE);
  // Clicking the row flips the switch, so trackball and touch behave the same.
  lv_obj_add_event_cb(r, [](lv_event_t* e) {
    lv_obj_t* sw = lv_obj_get_child((lv_obj_t*)lv_event_get_target(e), -1);
    if (lv_obj_has_state(sw, LV_STATE_CHECKED)) lv_obj_remove_state(sw, LV_STATE_CHECKED);
    else lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_send_event(sw, LV_EVENT_VALUE_CHANGED, nullptr);
  }, LV_EVENT_CLICKED, nullptr);
  if (cb) lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, user);
  return sw;
}

lv_obj_t* empty_state(lv_obj_t* parent, const char* icon, const char* title, const char* hint) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_top(box, 24, 0);
  lv_obj_set_style_pad_row(box, 4, 0);
  lv_obj_t* i = lv_label_create(box);
  lv_label_set_text(i, icon);
  lv_obj_set_style_text_font(i, font_display, 0);
  lv_obj_set_style_text_color(i, color::text_faint, 0);
  lv_obj_t* t = lv_label_create(box);
  lv_label_set_text(t, title);
  lv_obj_set_style_text_color(t, color::text, 0);
  lv_obj_t* h = lv_label_create(box);
  lv_label_set_text(h, hint);
  lv_obj_set_width(h, lv_pct(85));
  lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(h, font_small, 0);
  lv_obj_set_style_text_color(h, color::text_dim, 0);
  return box;
}
}  // namespace ui
