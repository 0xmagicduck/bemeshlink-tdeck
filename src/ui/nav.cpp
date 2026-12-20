// Screen stack, launcher, status bar, toasts and dialogs.
#include "ui.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/gps.h"
#include "core/power.h"
#include "core/sys.h"
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>

namespace ui {

static lv_group_t* g_group;
static App* g_stack[8];
static int g_depth = 0;          // 0 = launcher
static lv_obj_t* g_bar;
static lv_obj_t *g_time, *g_activity, *g_icons, *g_batt;
static uint32_t g_last_bar = 0;

struct Badge { const char* id; int count; char activity[24]; };
static Badge g_badges[16];

static Badge* badge_slot(const char* id, bool create) {
  for (auto& b : g_badges) if (b.id && strcmp(b.id, id) == 0) return &b;
  if (!create) return nullptr;
  for (auto& b : g_badges) if (!b.id) { b.id = id; return &b; }
  return nullptr;
}

lv_group_t* group() { return g_group; }
void focus(lv_obj_t* o) {
  if (lv_obj_get_group(o) != g_group) lv_group_add_obj(g_group, o);
  lv_group_focus_obj(o);
}
App* current() { return g_depth ? g_stack[g_depth - 1] : nullptr; }

static App* find_app(const char* id) {
  for (int i = 0; i < APP_COUNT; i++) if (strcmp(APPS[i]->id, id) == 0) return APPS[i];
  return nullptr;
}

static lv_obj_t* new_screen(lv_obj_t** root_out) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(scr, color::bg, 0);
  lv_obj_set_style_text_color(scr, color::text, 0);
  lv_obj_set_style_text_font(scr, font_body, 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* root = lv_obj_create(scr);
  lv_obj_remove_style_all(root);
  lv_obj_set_pos(root, 0, STATUS_H);
  lv_obj_set_size(root, W, H - STATUS_H);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
  *root_out = root;
  return scr;
}

// ---------------- launcher ----------------
static void tile_cb(lv_event_t* e) { open(((App*)lv_event_get_user_data(e))->id); }

static void build_launcher(lv_obj_t* root) {
  lv_obj_t* top = lv_obj_create(root);
  lv_obj_remove_style_all(top);
  lv_obj_set_size(top, lv_pct(100), 34);
  lv_obj_set_style_pad_hor(top, 10, 0);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* brand = lv_label_create(top);
  lv_label_set_text(brand, "BeMeshLink");
  lv_obj_set_style_text_font(brand, font_title, 0);
  lv_obj_set_style_text_color(brand, color::accent, 0);
  lv_obj_t* who = lv_label_create(top);
  lv_label_set_text(who, mesh_api::self().name);
  lv_obj_set_style_text_font(who, font_small, 0);
  lv_obj_set_style_text_color(who, color::text_dim, 0);

  lv_obj_t* grid = lv_obj_create(root);
  lv_obj_remove_style_all(grid);
  lv_obj_set_width(grid, lv_pct(100));
  lv_obj_set_flex_grow(grid, 1);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_all(grid, 8, 0);
  lv_obj_set_style_pad_gap(grid, 8, 0);
  lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  for (int i = 0; i < APP_COUNT; i++) {
    App* a = APPS[i];
    if (a->hidden) continue;
    lv_obj_t* t = lv_obj_create(grid);
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, 94, 72);
    lv_obj_set_style_radius(t, 12, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, color::surface, 0);
    lv_obj_set_style_bg_color(t, color::surface2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(t, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(t, color::accent, LV_STATE_FOCUS_KEY);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* ic = lv_label_create(t);
    lv_label_set_text(ic, a->icon);
    lv_obj_set_style_text_font(ic, font_title, 0);
    lv_obj_set_style_text_color(ic, a->accent ? lv_color_hex(a->accent) : color::accent, 0);
    lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 10, 10);
    lv_obj_t* nm = lv_label_create(t);
    lv_label_set_text(nm, a->name);
    lv_obj_set_style_text_color(nm, color::text, 0);
    lv_obj_align(nm, LV_ALIGN_BOTTOM_LEFT, 10, -8);
    Badge* b = badge_slot(a->id, false);
    if (b && b->count > 0) {
      lv_obj_t* bd = lv_label_create(t);
      char n[8];
      snprintf(n, sizeof n, "%d", b->count);
      lv_label_set_text(bd, n);
      lv_obj_set_style_bg_opa(bd, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(bd, color::accent, 0);
      lv_obj_set_style_text_color(bd, color::on_accent, 0);
      lv_obj_set_style_text_font(bd, font_small, 0);
      lv_obj_set_style_radius(bd, 8, 0);
      lv_obj_set_style_pad_hor(bd, 5, 0);
      lv_obj_align(bd, LV_ALIGN_TOP_RIGHT, -8, 8);
    }
    lv_obj_add_event_cb(t, tile_cb, LV_EVENT_CLICKED, a);
    lv_group_add_obj(g_group, t);
  }
}

static void show(App* app, bool forward) {
  lv_group_remove_all_objs(g_group);
  lv_obj_t* root;
  lv_obj_t* scr = new_screen(&root);
  if (app) app->create(root);
  else build_launcher(root);
  lv_screen_load_anim(scr, forward ? LV_SCR_LOAD_ANIM_MOVE_LEFT : LV_SCR_LOAD_ANIM_MOVE_RIGHT, 160, 0, true);
}

static char g_arg[96];
const char* open_arg() { return g_arg; }

void open(const char* id) { open(id, nullptr); }

void open(const char* id, const char* arg) {
  snprintf(g_arg, sizeof g_arg, "%s", arg ? arg : "");
  App* a = find_app(id);
  if (!a || g_depth >= (int)(sizeof g_stack / sizeof g_stack[0])) return;
  App* cur = current();
  if (cur == a) return;
  if (cur && cur->destroy) cur->destroy();
  g_stack[g_depth++] = a;
  show(a, true);
}

void back() {
  App* cur = current();
  if (!cur) return;
  if (cur->on_back && cur->on_back()) return;
  if (cur->destroy) cur->destroy();
  g_depth--;
  g_arg[0] = 0;
  show(current(), false);
}

void home() {
  App* cur = current();
  if (!cur) return;
  if (cur->destroy) cur->destroy();
  g_depth = 0;
  show(nullptr, false);
}

// ---------------- status bar ----------------
static lv_obj_t* bar_label(lv_obj_t* parent, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font_small, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

static void build_bar() {
  g_bar = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g_bar);
  lv_obj_set_size(g_bar, W, STATUS_H);
  lv_obj_set_style_bg_opa(g_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g_bar, lv_color_black(), 0);
  lv_obj_set_style_pad_hor(g_bar, 6, 0);
  lv_obj_set_flex_flow(g_bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g_bar, 6, 0);
  lv_obj_remove_flag(g_bar, LV_OBJ_FLAG_CLICKABLE);
  g_time = bar_label(g_bar, color::text);
  g_activity = bar_label(g_bar, color::accent);
  lv_obj_set_flex_grow(g_activity, 1);
  lv_label_set_long_mode(g_activity, LV_LABEL_LONG_DOT);
  g_icons = bar_label(g_bar, color::text_dim);
  g_batt = bar_label(g_bar, color::text);
}

static void refresh_bar() {
  char buf[64];
  uint32_t now = mesh_api::now();
  if (now > 1700000000) {
    time_t t = now;
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
  } else {
    snprintf(buf, sizeof buf, "--:--");
  }
  lv_label_set_text(g_time, buf);

  buf[0] = 0;
  for (auto& b : g_badges) {
    if (b.id && b.activity[0]) {
      if (buf[0]) strncat(buf, "  ", sizeof buf - strlen(buf) - 1);
      strncat(buf, b.activity, sizeof buf - strlen(buf) - 1);
    }
  }
  lv_label_set_text(g_activity, buf);

  char ic[48] = "";
  int unread = badge("messages");
  if (unread > 0) snprintf(ic + strlen(ic), sizeof ic - strlen(ic), LV_SYMBOL_ENVELOPE "%d ", unread);
  if (mesh_api::self().ble_connected) strcat(ic, LV_SYMBOL_BLUETOOTH " ");
  if (net::state() == net::State::Online) strcat(ic, LV_SYMBOL_WIFI " ");
  if (gps::enabled() && gps::fix().valid) strcat(ic, LV_SYMBOL_GPS " ");
  lv_label_set_text(g_icons, ic);

  uint8_t pct = power::battery_percent();
  const char* sym = power::on_usb() ? LV_SYMBOL_CHARGE : pct > 80 ? LV_SYMBOL_BATTERY_FULL
                  : pct > 55 ? LV_SYMBOL_BATTERY_3 : pct > 30 ? LV_SYMBOL_BATTERY_2
                  : pct > 10 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
  snprintf(buf, sizeof buf, "%s %u%%", sym, pct);
  lv_label_set_text(g_batt, buf);
  lv_obj_set_style_text_color(g_batt, pct <= 10 && !power::on_usb() ? color::danger : color::text, 0);
}

void set_badge(const char* id, int count) {
  Badge* b = badge_slot(id, true);
  if (b) b->count = count;
}
int badge(const char* id) {
  Badge* b = badge_slot(id, false);
  return b ? b->count : 0;
}
void set_activity(const char* id, const char* text) {
  Badge* b = badge_slot(id, true);
  if (!b) return;
  snprintf(b->activity, sizeof b->activity, "%s", text ? text : "");
}

// ---------------- toast ----------------
void toast(const char* text, Toast kind) {
  lv_obj_t* t = lv_label_create(lv_layer_top());
  lv_label_set_text(t, text);
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(t, LV_SIZE_CONTENT);
  lv_obj_set_style_max_width(t, W - 40, 0);
  lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
  lv_color_t edge = kind == Toast::Ok ? color::ok : kind == Toast::Warn ? color::warn
                  : kind == Toast::Error ? color::danger : color::accent;
  lv_obj_set_style_bg_color(t, color::surface2, 0);
  lv_obj_set_style_border_side(t, LV_BORDER_SIDE_LEFT, 0);
  lv_obj_set_style_border_width(t, 3, 0);
  lv_obj_set_style_border_color(t, edge, 0);
  lv_obj_set_style_text_color(t, color::text, 0);
  lv_obj_set_style_radius(t, 6, 0);
  lv_obj_set_style_pad_hor(t, 10, 0);
  lv_obj_set_style_pad_ver(t, 6, 0);
  lv_obj_align(t, LV_ALIGN_BOTTOM_MID, 0, -8);
  lv_obj_delete_delayed(t, 2600);
}

// ---------------- confirm dialog ----------------
struct Confirm { void (*cb)(bool, void*); void* ctx; lv_obj_t* scrim; };
static Confirm g_confirm;
static lv_group_t* g_modal_group;

static void set_indev_group(lv_group_t* grp) {
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
    if (lv_indev_get_type(i) == LV_INDEV_TYPE_KEYPAD || lv_indev_get_type(i) == LV_INDEV_TYPE_ENCODER)
      lv_indev_set_group(i, grp);
}

static void confirm_close(bool yes) {
  if (!g_confirm.scrim) return;
  lv_obj_delete(g_confirm.scrim);
  g_confirm.scrim = nullptr;
  set_indev_group(g_group);
  lv_group_delete(g_modal_group);
  g_modal_group = nullptr;
  if (g_confirm.cb) g_confirm.cb(yes, g_confirm.ctx);
}

void confirm(const char* title, const char* text, const char* yes, void (*cb)(bool, void*), void* ctx) {
  if (g_confirm.scrim) confirm_close(false);
  g_confirm = {cb, ctx, nullptr};
  lv_obj_t* s = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, W, H);
  lv_obj_set_style_bg_opa(s, LV_OPA_70, 0);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
  g_confirm.scrim = s;
  lv_obj_t* box = card(s);
  lv_obj_set_width(box, 260);
  lv_obj_center(box);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(box, 8, 0);
  lv_obj_t* t = lv_label_create(box);
  lv_label_set_text(t, title);
  lv_obj_set_style_text_font(t, font_title, 0);
  lv_obj_t* m = lv_label_create(box);
  lv_label_set_text(m, text);
  lv_obj_set_width(m, lv_pct(100));
  lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_color(m, color::text_dim, 0);
  lv_obj_t* btns = lv_obj_create(box);
  lv_obj_remove_style_all(btns);
  lv_obj_set_size(btns, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(btns, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btns, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(btns, 8, 0);
  g_modal_group = lv_group_create();
  lv_obj_t* no_b = button(btns, "Annuler", false, [](lv_event_t*) { confirm_close(false); }, nullptr);
  lv_obj_t* yes_b = button(btns, yes, true, [](lv_event_t*) { confirm_close(true); }, nullptr);
  lv_group_remove_obj(no_b);
  lv_group_remove_obj(yes_b);
  lv_group_add_obj(g_modal_group, no_b);
  lv_group_add_obj(g_modal_group, yes_b);
  lv_group_focus_obj(yes_b);
  set_indev_group(g_modal_group);
}

void key_event(uint32_t key) {
  if (key == LV_KEY_ESC) {
    if (g_confirm.scrim) confirm_close(false);
    else back();
  }
}

// ---------------- lifecycle ----------------
void begin() {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);   // Belgium
  tzset();
  g_group = lv_group_create();
  lv_group_set_wrap(g_group, true);
  set_indev_group(g_group);
  build_bar();
  for (int i = 0; i < APP_COUNT; i++) if (APPS[i]->boot) APPS[i]->boot();
  show(nullptr, true);
  refresh_bar();
}

void loop() {
  for (int i = 0; i < APP_COUNT; i++) if (APPS[i]->bg_loop) APPS[i]->bg_loop();
  uint32_t now = sys::millis();
  if (now - g_last_bar > 1000) {
    g_last_bar = now;
    refresh_bar();
  }
}
}  // namespace ui
