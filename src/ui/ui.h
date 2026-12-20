// Navigation, design tokens and shared widgets. Every screen is built from these so the whole
// firmware reads as one product. Change the look here (ui/theme.cpp), not in apps.
#pragma once
#include <lvgl.h>
#include "app.h"

namespace ui {

// ---- screen geometry (landscape 320x240) ----
constexpr int W = 320, H = 240, STATUS_H = 20;

// ---- colour tokens ----
namespace color {
extern const lv_color_t bg, surface, surface2, line, text, text_dim, text_faint;
extern const lv_color_t accent, on_accent, ok, warn, danger, info;
}
// ---- type ----
extern const lv_font_t* font_small;   // 12 px: captions, status bar
extern const lv_font_t* font_body;    // 14 px: lists, messages
extern const lv_font_t* font_title;   // 18 px: headers
extern const lv_font_t* font_display; // 28 px: big numbers
extern const lv_font_t* font_mono;    // keys, hex

// ---- navigation ----
void begin();                       // after lv_init and the display/input drivers
void open(const char* app_id);
// Opens an app with an argument it reads in create() via open_arg() (copied, <= 95 chars).
// Conventions: messages "dm:<64 hex pub key>" or "ch:<channel slot>"; nodes "key:<64 hex>";
// map "at:<lat>,<lon>".
void open(const char* app_id, const char* arg);
const char* open_arg();             // "" when opened without an argument
void back();                        // app's on_back first, then previous screen
void home();
App* current();
void loop();                        // bg_loop of every app + status bar refresh
lv_group_t* group();                // focus group bound to keyboard + trackball
void focus(lv_obj_t* obj);          // add to the group and focus

// ---- shared widgets ----
// Header row with back chevron, title and optional right-hand text; returns the header.
lv_obj_t* header(lv_obj_t* root, const char* title, const char* right = nullptr);
// Scrollable column filling the rest of root.
lv_obj_t* column(lv_obj_t* root);
// Focusable row: icon, title, detail line, right-hand value. Returns the row (user data = user).
lv_obj_t* row(lv_obj_t* list, const char* icon, const char* title, const char* detail,
              const char* value, lv_event_cb_t on_click, void* user);
lv_obj_t* section(lv_obj_t* list, const char* title);   // small caps divider
lv_obj_t* button(lv_obj_t* parent, const char* label, bool primary, lv_event_cb_t cb, void* user);
lv_obj_t* card(lv_obj_t* parent);
// Big figure with a caption under it; returns the value label for later updates.
lv_obj_t* stat(lv_obj_t* parent, const char* caption, const char* value);
lv_obj_t* textarea(lv_obj_t* parent, const char* placeholder, bool one_line);
lv_obj_t* toggle(lv_obj_t* parent, const char* label, bool on, lv_event_cb_t cb, void* user);
lv_obj_t* empty_state(lv_obj_t* parent, const char* icon, const char* title, const char* hint);

enum class Toast { Info, Ok, Warn, Error };
void toast(const char* text, Toast kind = Toast::Info);
// Modal question; cb gets true for confirm. Text is copied.
void confirm(const char* title, const char* text, const char* yes, void (*cb)(bool yes, void* ctx), void* ctx);

// ---- status bar ----
void set_badge(const char* app_id, int count);   // unread counts on launcher tiles + bar
int badge(const char* app_id);
// A short live indicator in the bar (e.g. "WD 12" while wardriving); nullptr clears.
void set_activity(const char* app_id, const char* text);

// ---- input from the hardware layer ----
void key_event(uint32_t key);   // LV_KEY_* or a character, after the indev
}  // namespace ui
