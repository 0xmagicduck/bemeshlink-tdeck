// Local widgets for Réglages, built on ui:: rows and colour tokens. Candidates for the shared kit.
#include "settings_ui.h"

namespace setui {

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

// ui::row children: [icon label] mid-column(title, detail) [value label]
static lv_obj_t* row_mid(lv_obj_t* row) {
  for (uint32_t i = 0; i < lv_obj_get_child_count(row); i++) {
    lv_obj_t* c = lv_obj_get_child(row, i);
    if (!lv_obj_check_type(c, &lv_label_class) && !lv_obj_check_type(c, &lv_switch_class)) return c;
  }
  return nullptr;
}

void row_detail(lv_obj_t* row, const char* text) {
  lv_obj_t* mid = row_mid(row);
  if (!mid) return;
  lv_obj_t* d = lv_obj_get_child(mid, 1);
  if (!d) {
    d = label(mid, "", ui::font_small, ui::color::text_dim);
    lv_obj_set_width(d, lv_pct(100));
    lv_label_set_long_mode(d, LV_LABEL_LONG_DOT);
  }
  lv_label_set_text(d, text);
}

void row_title_color(lv_obj_t* row, lv_color_t c) {
  lv_obj_t* mid = row_mid(row);
  if (mid && lv_obj_get_child(mid, 0)) lv_obj_set_style_text_color(lv_obj_get_child(mid, 0), c, 0);
}

void row_value(lv_obj_t* row, const char* text, lv_color_t c) {
  lv_obj_t* last = lv_obj_get_child(row, -1);
  if (!last || last == row_mid(row) || !lv_obj_check_type(last, &lv_label_class)) {
    last = label(row, "", ui::font_small, c);
  }
  lv_label_set_text(last, text);
  lv_obj_set_style_text_color(last, c, 0);
}

void row_icon_color(lv_obj_t* row, lv_color_t c) {
  lv_obj_t* first = lv_obj_get_child(row, 0);
  if (first && first != row_mid(row)) lv_obj_set_style_text_color(first, c, 0);
}

static void nav_cb(lv_event_t* e) { go((Page)(uintptr_t)lv_event_get_user_data(e)); }

lv_obj_t* nav_row(lv_obj_t* list, const char* icon, const char* title, const char* detail, Page target) {
  lv_obj_t* r = ui::row(list, icon, title, detail, LV_SYMBOL_RIGHT, nav_cb, (void*)(uintptr_t)target);
  row_value(r, LV_SYMBOL_RIGHT, ui::color::text_faint);
  if (icon) row_icon_color(r, ui::color::text_dim);
  return r;
}

lv_obj_t* switch_row(lv_obj_t* list, const char* title, const char* detail, bool on, lv_event_cb_t cb) {
  lv_obj_t* r = ui::row(list, nullptr, title, detail, nullptr, nullptr, nullptr);
  lv_obj_t* sw = lv_switch_create(r);
  lv_obj_set_size(sw, 36, 20);
  lv_obj_set_style_bg_color(sw, ui::color::surface2, 0);
  lv_obj_set_style_bg_color(sw, ui::color::accent, LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sw, ui::color::text, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, ui::color::on_accent, LV_PART_KNOB | LV_STATE_CHECKED);
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_remove_flag(sw, LV_OBJ_FLAG_CLICKABLE);   // the row owns the tap, so touch and trackball match
  lv_obj_add_event_cb(r, [](lv_event_t* e) {
    lv_obj_t* sw = lv_obj_get_child((lv_obj_t*)lv_event_get_current_target(e), -1);
    if (lv_obj_has_state(sw, LV_STATE_CHECKED)) lv_obj_remove_state(sw, LV_STATE_CHECKED);
    else lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_send_event(sw, LV_EVENT_VALUE_CHANGED, nullptr);
  }, LV_EVENT_CLICKED, nullptr);
  if (cb) lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
  return r;
}

bool switch_on(lv_event_t* e) { return lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED); }

static lv_obj_t* step_button(lv_obj_t* parent, const char* sym, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, 32, 28);
  lv_obj_set_style_radius(b, 6, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, ui::color::surface2, 0);
  lv_obj_set_style_bg_color(b, ui::color::line, LV_STATE_PRESSED);
  lv_obj_set_style_outline_width(b, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(b, ui::color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_pad(b, 0, LV_STATE_FOCUS_KEY);
  lv_obj_t* l = label(b, sym, ui::font_body, ui::color::text);
  lv_obj_center(l);
  lv_obj_set_ext_click_area(b, 4);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  lv_group_add_obj(ui::group(), b);
  return b;
}

lv_obj_t* stepper(lv_obj_t* list, const char* title, const char* value, lv_event_cb_t minus, lv_event_cb_t plus) {
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), 38);
  lv_obj_set_style_pad_left(r, 8, 0);
  lv_obj_set_style_pad_right(r, 4, 0);
  lv_obj_set_style_radius(r, 8, 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(r, ui::color::surface, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 4, 0);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* t = label(r, title, ui::font_body, ui::color::text);
  lv_obj_set_flex_grow(t, 1);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  step_button(r, LV_SYMBOL_MINUS, minus);
  lv_obj_t* v = label(r, value, ui::font_body, ui::color::text);
  lv_obj_set_width(v, 68);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
  step_button(r, LV_SYMBOL_PLUS, plus);
  return v;
}

lv_obj_t* hint(lv_obj_t* list, const char* text) {
  lv_obj_t* l = label(list, text, ui::font_small, ui::color::text_dim);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_pad_hor(l, 4, 0);
  return l;
}

Status status(lv_obj_t* list) {
  Status s;
  s.box = ui::card(list);
  lv_obj_set_style_pad_all(s.box, 10, 0);
  lv_obj_set_flex_flow(s.box, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(s.box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(s.box, 10, 0);
  s.dot = lv_obj_create(s.box);
  lv_obj_remove_style_all(s.dot);
  lv_obj_set_size(s.dot, 8, 8);
  lv_obj_set_style_margin_top(s.dot, 5, 0);
  lv_obj_set_style_radius(s.dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(s.dot, LV_OPA_COVER, 0);
  lv_obj_t* col = lv_obj_create(s.box);
  lv_obj_remove_style_all(col);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 2, 0);
  s.title = label(col, "", ui::font_body, ui::color::text);
  lv_obj_set_width(s.title, lv_pct(100));
  lv_label_set_long_mode(s.title, LV_LABEL_LONG_DOT);
  s.detail = label(col, "", ui::font_small, ui::color::text_dim);
  lv_obj_set_width(s.detail, lv_pct(100));
  lv_label_set_long_mode(s.detail, LV_LABEL_LONG_WRAP);
  return s;
}

void status_set(const Status& s, lv_color_t dot, const char* title, const char* detail) {
  lv_obj_set_style_bg_color(s.dot, dot, 0);
  lv_label_set_text(s.title, title);
  lv_label_set_text(s.detail, detail ? detail : "");
  if (detail && *detail) lv_obj_remove_flag(s.detail, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s.detail, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* signal_bars(lv_obj_t* parent, int lit) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, 16, 12);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
  for (int i = 0; i < 4; i++) {
    lv_obj_t* b = lv_obj_create(box);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 3, 3 + i * 3);
    lv_obj_align(b, LV_ALIGN_BOTTOM_LEFT, i * 4 + 1, 0);
    lv_obj_set_style_radius(b, 1, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, i < lit ? ui::color::text : ui::color::line, 0);
  }
  return box;
}

lv_obj_t* lock_icon(lv_obj_t* parent) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, 10, 12);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* shackle = lv_obj_create(box);
  lv_obj_remove_style_all(shackle);
  lv_obj_set_size(shackle, 6, 8);
  lv_obj_align(shackle, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_radius(shackle, 3, 0);
  lv_obj_set_style_border_width(shackle, 1, 0);
  lv_obj_set_style_border_color(shackle, ui::color::text_dim, 0);
  lv_obj_t* body = lv_obj_create(box);
  lv_obj_remove_style_all(body);
  lv_obj_set_size(body, 10, 7);
  lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_radius(body, 2, 0);
  lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(body, ui::color::text_dim, 0);
  return box;
}

lv_obj_t* button_bar(lv_obj_t* list) {
  lv_obj_t* b = lv_obj_create(list);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(b, 8, 0);
  lv_obj_set_style_pad_all(b, 2, 0);   // room for the focus outline
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  return b;
}

void msg(lv_obj_t* l, const char* text, lv_color_t c) {
  lv_label_set_text(l, text ? text : "");
  lv_obj_set_style_text_color(l, c, 0);
  if (text && *text) lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
}

void stepper_limits(lv_obj_t* value, bool at_min, bool at_max) {
  lv_obj_t* r = lv_obj_get_parent(value);
  lv_obj_t* minus = lv_obj_get_child(r, 1);
  lv_obj_t* plus = lv_obj_get_child(r, 3);
  if (minus) lv_obj_set_style_text_color(lv_obj_get_child(minus, 0), at_min ? ui::color::text_faint : ui::color::text, 0);
  if (plus) lv_obj_set_style_text_color(lv_obj_get_child(plus, 0), at_max ? ui::color::text_faint : ui::color::text, 0);
}

void focus_restore(lv_obj_t* obj) {
  lv_group_focus_obj(obj);
  lv_obj_add_state(obj, LV_STATE_FOCUS_KEY);   // the trackball user should see where they are
  lv_obj_scroll_to_view_recursive(obj, LV_ANIM_OFF);
}

void destructive_confirm() {
  // ui::confirm has no destructive style yet: recolour its last button and put focus on "Annuler".
  lv_obj_t* scrim = lv_obj_get_child(lv_layer_top(), -1);
  if (!scrim) return;
  static lv_obj_t* buttons[4];
  static int n;
  n = 0;
  lv_obj_tree_walk(scrim, [](lv_obj_t* o, void*) {
    if (lv_obj_check_type(o, &lv_button_class) && n < 4) buttons[n++] = o;
    return LV_OBJ_TREE_WALK_NEXT;
  }, nullptr);
  if (n < 2) return;
  lv_obj_t* yes = buttons[n - 1];
  lv_obj_set_style_bg_color(yes, ui::color::danger, 0);
  if (lv_obj_t* l = lv_obj_get_child(yes, 0)) lv_obj_set_style_text_color(l, ui::color::text, 0);
  lv_group_focus_obj(buttons[0]);
}

static lv_obj_t* scroller(lv_obj_t* o) {
  lv_obj_t* p = lv_obj_get_parent(o);
  while (p && !lv_obj_has_flag(p, LV_OBJ_FLAG_SCROLLABLE)) p = lv_obj_get_parent(p);
  return p;
}

void scroll_top_on_focus(lv_obj_t* obj) {
  lv_obj_add_event_cb(obj, [](lv_event_t* e) {
    if (lv_obj_t* p = scroller((lv_obj_t*)lv_event_get_target(e))) lv_obj_scroll_to_y(p, 0, LV_ANIM_ON);
  }, LV_EVENT_FOCUSED, nullptr);
}

void scroll_end_on_focus(lv_obj_t* obj) {
  lv_obj_add_event_cb(obj, [](lv_event_t* e) {
    if (lv_obj_t* p = scroller((lv_obj_t*)lv_event_get_target(e))) lv_obj_scroll_to_y(p, LV_COORD_MAX, LV_ANIM_ON);
  }, LV_EVENT_FOCUSED, nullptr);
}
}  // namespace setui
