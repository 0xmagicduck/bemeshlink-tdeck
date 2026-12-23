// Shared state and local widgets of the Nodes app (nodes.cpp = shell + list, nodes_views.cpp = the rest).
#pragma once
#include <lvgl.h>
#include "ui/ui.h"
#include "core/mesh_api.h"
#include "nodes_logic.h"

namespace nodes {

enum View : uint8_t { V_LIST, V_DETAIL, V_ME, V_QR, V_STATUS, V_TRACE, V_LOGIN, V_TELEMETRY, V_PATH, V_CONSOLE, V_FOUND };

extern lv_obj_t* g_root;      // app root; null while the app is closed
extern View g_view;
extern uint8_t g_key[32];     // contact shown on the detail screens

void go(View v);              // rebuilds the screen on the next LVGL pass (safe inside callbacks)
void build_view(View v, lv_obj_t* root);   // nodes_views.cpp: every view but the list
bool find_contact(const uint8_t key[32], mesh_api::Contact& out);
Origin my_origin();           // GPS fix, else the advertised position

// ---- local widgets (proposed for the shared kit, see the report) ----
lv_obj_t* avatar(lv_obj_t* parent, const mesh_api::Contact& c, int size);
lv_obj_t* avatar_text(lv_obj_t* parent, const char* text, int size, lv_color_t bg, lv_color_t fg, const lv_font_t* font);
lv_obj_t* arrow(lv_obj_t* parent, int size, double bearing, lv_color_t col);   // north-up bearing arrow
lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t col);
lv_obj_t* busy(lv_obj_t* parent, const char* title, const char* hint);          // spinner state
lv_obj_t* hstack(lv_obj_t* parent, int gap);
lv_obj_t* vstack(lv_obj_t* parent, int gap);
void focus_ring(lv_obj_t* o);                    // trackball focus + pressed look for custom rows
void kfocus(lv_obj_t* o);                        // focus and show the ring even when set by code

// ---- background work (nodes_views.cpp) ----
void views_on_event(const mesh_api::Event& ev);
void views_loop();
void views_reset();           // forget pending requests when the app closes

// Nodes heard but not stored (auto-add off, hop limit, or contact table full): nodes.cpp keeps them.
constexpr int FOUND_MAX = 12;
int found_count();
const mesh_api::Contact& found_at(int i);
void found_add(const uint8_t* pub_key);

}  // namespace nodes
