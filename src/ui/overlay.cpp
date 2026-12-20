// Toasts, confirm dialog, context menu (bottom sheet) and the emoji picker.
// One modal at a time: it owns a focus group, ESC (trackball left) and taps on the scrim cancel it.
#include "internal.h"
#include "fonts/emoji_set.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace ui {

static void set_indev_group(lv_group_t* grp) {
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
    if (lv_indev_get_type(i) == LV_INDEV_TYPE_KEYPAD || lv_indev_get_type(i) == LV_INDEV_TYPE_ENCODER)
      lv_indev_set_group(i, grp);
}
void modal_enter(lv_group_t* grp) { set_indev_group(grp); }
void modal_leave() { set_indev_group(group()); }

// ---------------- modal frame ----------------
struct Modal {
  lv_obj_t* scrim;
  lv_group_t* grp;
  void (*cancel)();   // closes with "no answer"
};
static Modal g_modal;

bool overlay_open() { return g_modal.scrim != nullptr; }

static void modal_close() {
  if (!g_modal.scrim) return;
  modal_leave();
  lv_group_delete(g_modal.grp);   // first: deleting focused objects would make the group refocus
  g_modal.grp = nullptr;
  lv_obj_delete(g_modal.scrim);
  g_modal.scrim = nullptr;
  g_modal.cancel = nullptr;
}

bool overlay_close_top() {
  if (!g_modal.scrim) return false;
  if (g_modal.cancel) g_modal.cancel();
  else modal_close();
  return true;
}

static void scrim_click_cb(lv_event_t* e) {
  if (lv_event_get_target(e) == lv_event_get_current_target(e)) overlay_close_top();   // tap outside
}

static lv_obj_t* modal_open(void (*cancel)(), bool wrap) {
  overlay_close_top();
  lv_obj_t* s = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, W, H);
  lv_obj_set_style_bg_opa(s, LV_OPA_60, 0);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(s, scrim_click_cb, LV_EVENT_CLICKED, nullptr);
  g_modal = {s, lv_group_create(), cancel};
  lv_group_set_wrap(g_modal.grp, wrap);
  lv_group_set_focus_cb(g_modal.grp, scroll_focused_into_view);
  return s;
}

// Moves a widget the kit just put in the screen group into the modal's group.
static void adopt(lv_obj_t* o) {
  if (lv_obj_get_group(o)) lv_group_remove_obj(o);
  lv_group_add_obj(g_modal.grp, o);
}

static void slide_y(void* o, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t*)o, v, 0); }
static void slide_in(lv_obj_t* o, int from) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, slide_y);
  lv_anim_set_values(&a, from, 0);
  lv_anim_set_duration(&a, 140);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

// Bottom sheet: rounded top corners, the bottom ones pushed off screen.
static lv_obj_t* sheet(lv_obj_t* scrim, int max_h) {
  lv_obj_t* sh = lv_obj_create(scrim);
  lv_obj_remove_style_all(sh);
  lv_obj_set_width(sh, W);
  lv_obj_set_height(sh, LV_SIZE_CONTENT);
  lv_obj_set_style_max_height(sh, max_h + 12, 0);
  lv_obj_set_style_bg_opa(sh, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(sh, color::surface, 0);
  lv_obj_set_style_radius(sh, 12, 0);
  lv_obj_set_style_pad_hor(sh, SP1, 0);
  lv_obj_set_style_pad_top(sh, SP1, 0);
  lv_obj_set_style_pad_bottom(sh, 12 + SP1, 0);
  lv_obj_set_flex_flow(sh, LV_FLEX_FLOW_COLUMN);
  lv_obj_align(sh, LV_ALIGN_BOTTOM_MID, 0, 12);
  lv_obj_add_flag(sh, LV_OBJ_FLAG_CLICKABLE);   // taps on the sheet do not reach the scrim
  lv_obj_remove_flag(sh, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* grip = lv_obj_create(sh);
  lv_obj_remove_style_all(grip);
  lv_obj_set_size(grip, 28, 3);
  lv_obj_set_style_radius(grip, 2, 0);
  lv_obj_set_style_bg_opa(grip, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(grip, color::line, 0);
  lv_obj_set_style_align(grip, LV_ALIGN_TOP_MID, 0);
  lv_obj_add_flag(grip, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_style_translate_y(grip, 2, 0);
  slide_in(sh, 40);
  return sh;
}

static lv_obj_t* sheet_title(lv_obj_t* sh, const char* title) {
  char up[64];
  upper_utf8(title, up, sizeof up);
  lv_obj_t* t = label(sh, up, font_small_strong, color::text_faint);
  lv_obj_set_style_text_letter_space(t, 1, 0);
  lv_obj_set_style_pad_left(t, SP2, 0);
  lv_obj_set_style_pad_top(t, 10, 0);
  lv_obj_set_style_pad_bottom(t, 6, 0);
  return t;
}

// ---------------- toast ----------------
static lv_obj_t* g_toast;
static void toast_deleted_cb(lv_event_t* e) {
  if (g_toast == lv_event_get_current_target(e)) g_toast = nullptr;
}

void toast(const char* text, Toast kind) {
  if (g_toast) lv_obj_delete(g_toast);
  lv_obj_t* t = lv_obj_create(lv_layer_top());
  g_toast = t;
  lv_obj_remove_style_all(t);
  lv_obj_set_size(t, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_max_width(t, W - 2 * PAD, 0);
  lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(t, color::surface2, 0);
  lv_obj_set_style_radius(t, 8, 0);
  lv_obj_set_style_pad_hor(t, SP3, 0);
  lv_obj_set_style_pad_ver(t, SP2, 0);
  lv_obj_set_style_pad_column(t, SP2, 0);
  lv_obj_set_style_border_width(t, 1, 0);
  lv_obj_set_style_border_color(t, color::line, 0);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(t, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
  const char* sym = kind == Toast::Ok ? LV_SYMBOL_OK : kind == Toast::Warn ? LV_SYMBOL_WARNING
                  : kind == Toast::Error ? LV_SYMBOL_CLOSE : icon::INFO;
  lv_color_t c = kind == Toast::Ok ? color::ok : kind == Toast::Warn ? color::warn
               : kind == Toast::Error ? color::danger : color::accent;
  label(t, sym, font_body, c);
  lv_obj_t* l = label(t, text, font_body, color::text);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_max_width(l, W - 2 * PAD - 2 * SP3 - 24, 0);
  lv_obj_align(t, LV_ALIGN_BOTTOM_MID, 0, -SP3);
  lv_obj_add_event_cb(t, toast_deleted_cb, LV_EVENT_DELETE, nullptr);
  slide_in(t, 10);
  lv_obj_fade_out(t, 160, kind == Toast::Error ? 3600 : 2400);
  lv_obj_delete_delayed(t, kind == Toast::Error ? 3800 : 2600);
}

// ---------------- confirm ----------------
static struct { void (*cb)(bool, void*); void* ctx; } g_confirm;

static void confirm_finish(bool yes) {
  auto cb = g_confirm.cb;
  void* ctx = g_confirm.ctx;
  g_confirm = {};
  modal_close();
  if (cb) cb(yes, ctx);
}
static void confirm_cancel() { confirm_finish(false); }

void confirm(const char* title, const char* text, const char* yes, void (*cb)(bool, void*), void* ctx, bool danger) {
  lv_obj_t* s = modal_open(confirm_cancel, true);
  g_confirm = {cb, ctx};
  lv_obj_t* box = lv_obj_create(s);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, 272, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(box, color::surface, 0);
  lv_obj_set_style_border_width(box, 1, 0);
  lv_obj_set_style_border_color(box, color::surface2, 0);
  lv_obj_set_style_radius(box, 12, 0);
  lv_obj_set_style_pad_all(box, SP4, 0);
  lv_obj_set_style_pad_row(box, SP2, 0);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_center(box);
  lv_obj_t* t = label(box, title, font_title, color::text);
  lv_obj_set_width(t, lv_pct(100));
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  if (text && *text) {
    lv_obj_t* m = label(box, text, font_body, color::text_dim);
    lv_obj_set_width(m, lv_pct(100));
    lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(m, 2, 0);
  }
  lv_obj_t* btns = lv_obj_create(box);
  lv_obj_remove_style_all(btns);
  lv_obj_set_size(btns, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_top(btns, SP2, 0);
  lv_obj_set_flex_flow(btns, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btns, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(btns, SP2, 0);
  lv_obj_t* no_b = button(btns, "Annuler", false, [](lv_event_t*) { confirm_finish(false); }, nullptr);
  lv_obj_t* yes_b = danger ? danger_button(btns, yes, [](lv_event_t*) { confirm_finish(true); }, nullptr)
                           : button(btns, yes, true, [](lv_event_t*) { confirm_finish(true); }, nullptr);
  adopt(no_b);
  adopt(yes_b);
  lv_group_focus_obj(danger ? no_b : yes_b);   // a destructive answer is never the default
  modal_enter(g_modal.grp);
}

// ---------------- menu ----------------
static struct { void (*cb)(int, void*); void* ctx; } g_menu;

static void menu_finish(int idx) {
  auto cb = g_menu.cb;
  void* ctx = g_menu.ctx;
  g_menu = {};
  modal_close();
  if (cb) cb(idx, ctx);
}
static void menu_cancel() { menu_finish(-1); }
static void menu_item_cb(lv_event_t* e) { menu_finish((int)(intptr_t)lv_event_get_user_data(e)); }

void menu(const char* title, const MenuItem* items, int count, void (*cb)(int, void*), void* ctx) {
  lv_obj_t* s = modal_open(menu_cancel, true);
  g_menu = {cb, ctx};
  lv_obj_t* sh = sheet(s, 200);
  if (title && *title) sheet_title(sh, title);
  lv_obj_t* list = lv_obj_create(sh);
  lv_obj_remove_style_all(list);
  lv_obj_set_width(list, lv_pct(100));
  lv_obj_set_height(list, LV_SIZE_CONTENT);
  lv_obj_set_style_max_height(list, title && *title ? 172 : 196, 0);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_ACTIVE);
  for (int i = 0; i < count; i++) {
    lv_obj_t* r = row(list, items[i].icon, items[i].label, nullptr, nullptr, menu_item_cb, (void*)(intptr_t)i);
    if (items[i].danger) {
      lv_obj_set_style_text_color(r, color::danger, 0);
      lv_obj_set_style_text_color(lv_obj_get_child(r, 0), color::danger, 0);
    }
    adopt(r);
  }
  modal_enter(g_modal.grp);
}

// ---------------- emoji picker ----------------
// The grid is one focus stop with its own cursor. A keypad only sends NEXT/PREV to the group, so an
// invisible proxy after the grid turns NEXT into "row down", and PREV (which lands on the tabs) into
// "row up" unless the cursor is already on the first row.
static constexpr int PK_COLS = 9, PK_CELL_W = 34, PK_CELL_H = 32;
static struct {
  void (*cb)(const char*, void*);
  void* ctx;
  lv_obj_t *tabs, *grid, *proxy, *last;
  int cat, cursor;
} g_pk;

// Tab 0 is "recently used" when there is any; the generated categories follow.
static const char* g_pk_recent[24];
static EmojiCategory g_pk_recent_cat;
static int pk_ncat() { return (g_pk_recent_cat.count ? 1 : 0) + EMOJI_CATEGORY_COUNT; }
static const EmojiCategory& pk_cat(int i) {
  if (g_pk_recent_cat.count) { if (i == 0) return g_pk_recent_cat; i--; }
  return EMOJI_CATEGORIES[i];
}

static void pk_finish(const char* emoji) {
  auto cb = g_pk.cb;
  void* ctx = g_pk.ctx;
  g_pk = {};
  emoji_used(emoji);
  modal_close();
  if (cb) cb(emoji, ctx);
}
static void pk_cancel() { pk_finish(nullptr); }

static void pk_set_cursor(int i) {
  const EmojiCategory& c = pk_cat(g_pk.cat);
  if (i < 0) i = 0;
  if (i >= c.count) i = c.count - 1;
  lv_obj_t* old = lv_obj_get_child(g_pk.grid, g_pk.cursor);
  if (old) lv_obj_remove_state(old, LV_STATE_CHECKED);
  g_pk.cursor = i;
  lv_obj_t* cell = lv_obj_get_child(g_pk.grid, i);
  lv_obj_add_state(cell, LV_STATE_CHECKED);
  lv_obj_scroll_to_view(cell, LV_ANIM_OFF);
}

static void pk_cell_cb(lv_event_t* e) {
  pk_finish(pk_cat(g_pk.cat).emoji[lv_obj_get_index((lv_obj_t*)lv_event_get_current_target(e))]);
}

static void pk_fill() {
  lv_obj_clean(g_pk.grid);
  const EmojiCategory& c = pk_cat(g_pk.cat);
  int lh = lv_font_get_line_height(font_emoji);
  for (int i = 0; i < c.count; i++) {
    lv_obj_t* cell = lv_label_create(g_pk.grid);
    lv_label_set_text(cell, c.emoji[i]);
    lv_obj_set_size(cell, PK_CELL_W, PK_CELL_H);
    lv_obj_set_style_text_font(cell, font_emoji, 0);
    lv_obj_set_style_text_align(cell, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(cell, (PK_CELL_H - lh) / 2, 0);
    lv_obj_set_style_radius(cell, 6, 0);
    lv_obj_set_style_text_color(cell, color::text, 0);
    lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(cell, color::surface2, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(cell, color::accent, LV_STATE_CHECKED | ON_FOCUS);
    lv_obj_set_style_text_color(cell, color::on_accent, LV_STATE_CHECKED | ON_FOCUS);
    lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(cell, color::line, LV_STATE_PRESSED);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(cell, pk_cell_cb, LV_EVENT_CLICKED, nullptr);
  }
  g_pk.cursor = 0;
  lv_obj_scroll_to_y(g_pk.grid, 0, LV_ANIM_OFF);
  pk_set_cursor(0);
  sync_paint(g_pk.grid);
}

static void pk_tab_cb(lv_event_t* e) {
  g_pk.cat = tabs_active((lv_obj_t*)lv_event_get_current_target(e));
  pk_fill();
}

static void pk_grid_key_cb(lv_event_t* e) {
  if (lv_event_get_key(e) == LV_KEY_RIGHT) {
    int n = pk_cat(g_pk.cat).count;
    pk_set_cursor((g_pk.cursor + 1) % n);
  }
}
static void pk_grid_click_cb(lv_event_t*) {   // keypad Enter
  lv_indev_t* in = lv_indev_active();
  if (in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) return;
  pk_finish(pk_cat(g_pk.cat).emoji[g_pk.cursor]);
}
static void pk_grid_focus_cb(lv_event_t*) { g_pk.last = g_pk.grid; }

static void pk_proxy_focus_cb(lv_event_t*) {   // NEXT from the grid: one row down
  if (!g_pk.grid) return;
  int n = pk_cat(g_pk.cat).count;
  int down = g_pk.cursor + PK_COLS;
  int last_row_start = (n - 1) / PK_COLS * PK_COLS;
  if (down < n) pk_set_cursor(down);
  else if (g_pk.cursor < last_row_start) pk_set_cursor(n - 1);
  lv_group_focus_obj(g_pk.grid);
}

static void pk_tabs_focus_cb(lv_event_t*) {   // PREV from the grid lands here
  if (!g_pk.grid) return;
  if (g_pk.last == g_pk.grid && g_pk.cursor >= PK_COLS) {
    pk_set_cursor(g_pk.cursor - PK_COLS);
    lv_group_focus_obj(g_pk.grid);
    return;
  }
  g_pk.last = g_pk.tabs;
}

void emoji_picker(void (*cb)(const char*, void*), void* ctx) {
  lv_obj_t* s = modal_open(pk_cancel, false);
  g_pk = {};
  g_pk.cb = cb;
  g_pk.ctx = ctx;
  lv_obj_t* sh = sheet(s, 196);
  lv_obj_set_height(sh, 196 + 12);
  lv_obj_set_style_pad_top(sh, 10, 0);
  lv_obj_set_style_pad_row(sh, SP1, 0);

  g_pk_recent_cat = {"Récents", "\U0001F558", g_pk_recent, emoji_recent(g_pk_recent, 24)};
  const char* icons[16];
  int n = pk_ncat() < 16 ? pk_ncat() : 16;
  for (int i = 0; i < n; i++) icons[i] = pk_cat(i).icon;
  g_pk.tabs = tabs(sh, icons, n, 0, pk_tab_cb, nullptr);
  for (uint32_t i = 0; i < lv_obj_get_child_count(g_pk.tabs); i++)
    lv_obj_set_style_text_font(lv_obj_get_child(g_pk.tabs, i), font_body, 0);
  adopt(g_pk.tabs);
  lv_obj_add_event_cb(g_pk.tabs, pk_tabs_focus_cb, LV_EVENT_FOCUSED, nullptr);

  g_pk.grid = lv_obj_create(sh);
  lv_obj_remove_style_all(g_pk.grid);
  lv_obj_set_width(g_pk.grid, PK_COLS * PK_CELL_W);
  lv_obj_set_flex_grow(g_pk.grid, 1);
  lv_obj_set_style_align(g_pk.grid, LV_ALIGN_TOP_MID, 0);
  lv_obj_set_flex_flow(g_pk.grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_scroll_dir(g_pk.grid, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(g_pk.grid, LV_SCROLLBAR_MODE_OFF);
  lv_obj_remove_flag(g_pk.grid, LV_OBJ_FLAG_SCROLL_WITH_ARROW);   // RIGHT moves the cursor, not the view
  lv_obj_add_flag(g_pk.grid, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(g_pk.grid, pk_grid_key_cb, LV_EVENT_KEY, nullptr);
  lv_obj_add_event_cb(g_pk.grid, pk_grid_click_cb, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(g_pk.grid, pk_grid_focus_cb, LV_EVENT_FOCUSED, nullptr);
  focus_surface(g_pk.grid, false);
  lv_group_add_obj(g_modal.grp, g_pk.grid);

  g_pk.proxy = lv_obj_create(sh);
  lv_obj_remove_style_all(g_pk.proxy);
  lv_obj_set_size(g_pk.proxy, 1, 1);
  lv_obj_add_flag(g_pk.proxy, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_add_event_cb(g_pk.proxy, pk_proxy_focus_cb, LV_EVENT_FOCUSED, nullptr);
  lv_group_add_obj(g_modal.grp, g_pk.proxy);

  pk_fill();
  lv_group_focus_obj(g_pk.grid);
  modal_enter(g_modal.grp);
}

// The screen under the overlay is going away: close it without calling back into the app (its
// callbacks and contexts, e.g. a composer's textarea, are about to be freed).
void overlay_dismiss() {
  g_confirm = {};
  g_menu = {};
  g_pk = {};
  modal_close();
}
}  // namespace ui
