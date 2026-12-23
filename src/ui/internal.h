// Shared between the ui/*.cpp files; apps never include this.
#pragma once
#include "ui.h"

namespace ui {
// Paint state: descendants of a focused row/key/button carry it so their text turns black on yellow.
constexpr lv_state_t ON_FOCUS = LV_STATE_USER_1;

void theme_init(lv_display_t* disp);   // fonts, shared styles, LVGL theme for raw widgets
// Copies the FOCUSED state of obj onto its descendants as ON_FOCUS (call after adding children).
void sync_paint(lv_obj_t* obj);
// Makes obj a focus surface: yellow fill on focus, children repainted. Adds it to the group.
void focus_surface(lv_obj_t* obj, bool add_to_group = true);
lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color);
// Single line, ellipsis when too long (LONG_DOT alone wraps when the height is automatic).
void one_line(lv_obj_t* label);
// A label that turns black (dimmed by opa) on a focused parent.
void paint_label(lv_obj_t* label, lv_opa_t focus_opa = LV_OPA_COVER);

// Overlays (overlay.cpp) take the input with their own group.
void modal_enter(lv_group_t* grp);
void modal_leave();
bool overlay_close_top();   // ESC: closes the open overlay; false when none
void overlay_dismiss();     // closes it with no callback (screen change)

// Home (home.cpp)
void home_build(lv_obj_t* root);
void home_destroy();
void home_tick();           // once a second while home is on screen
void home_note_rx();        // a frame was heard (mesh pulse)
void home_quick_actions();  // the sheet opened by Space on home
void home_opened(const char* app_id);   // focus returns to it
// Status bar colours and styles after a theme change (nav.cpp)
void theme_changed();

// Status bar (nav.cpp)
void bar_set_home(bool on_home);
const char* bar_activities();               // every live activity, joined ("" when none)
const char* activity(const char* app_id);   // "" when none
}  // namespace ui
