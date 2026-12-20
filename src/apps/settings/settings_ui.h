// Réglages: page navigation inside the app and the few local widgets the shared kit lacks.
#pragma once
#include <lvgl.h>
#include "ui/ui.h"

namespace setui {

enum Page : uint8_t {
  P_MAIN, P_WIFI, P_WIFI_JOIN, P_WIFI_API, P_RADIO, P_RADIO_CUSTOM, P_NODE, P_NODE_NAME,
  P_BT, P_BT_PIN, P_DISPLAY, P_GPS, P_STORAGE, P_ABOUT, P_BATTERY, P_SOUND,
};

// ---- navigation (settings.cpp) ----
void go(Page p);                 // rebuilds the screen on the next LVGL pass (safe from event callbacks)
Page page_now();
Page page_before();              // page shown before this one (focus restore on the way back)
uint32_t generation();           // bumps on every rebuild: async callbacks compare it before touching widgets
// Clears the screen, adds the header and a scrolling column; returns the column.
lv_obj_t* page(const char* title);
void on_tick(void (*fn)());      // called every second while the current page is shown
void scroll_on_focus_all();      // after adding focusable widgets to a built page
extern char g_arg[48];           // small argument passed between pages (Wi-Fi SSID)
extern bool g_arg_secure;

// ---- local widgets (settings_widgets.cpp) ----
// Navigation row with a chevron; detail can be updated with row_detail().
lv_obj_t* nav_row(lv_obj_t* list, const char* icon, const char* title, const char* detail, Page target);
void row_detail(lv_obj_t* row, const char* text);
void row_title_color(lv_obj_t* row, lv_color_t c);
void row_icon_color(lv_obj_t* row, lv_color_t c);   // calmer than the kit's accent icons
void row_value(lv_obj_t* row, const char* text, lv_color_t c);
// Row with a switch; the whole row toggles. cb gets LV_EVENT_VALUE_CHANGED on the switch.
lv_obj_t* switch_row(lv_obj_t* list, const char* title, const char* detail, bool on, lv_event_cb_t cb);
bool switch_on(lv_event_t* e);
// Title on the left, [-] value [+] on the right. Returns the value label.
lv_obj_t* stepper(lv_obj_t* list, const char* title, const char* value, lv_event_cb_t minus, lv_event_cb_t plus);
// Small wrapped paragraph in text_dim (help under a control).
lv_obj_t* hint(lv_obj_t* list, const char* text);
// Status block: coloured dot, title, detail. Update with status_set().
struct Status { lv_obj_t *box, *dot, *title, *detail; };
Status status(lv_obj_t* list);
void status_set(const Status& s, lv_color_t dot, const char* title, const char* detail);
// Four signal bars (0-4 lit), 16x12.
lv_obj_t* signal_bars(lv_obj_t* parent, int lit);
lv_obj_t* lock_icon(lv_obj_t* parent);
// Horizontal button row; buttons share the width.
lv_obj_t* button_bar(lv_obj_t* list);
// Scroll the column to the top / bottom when obj gets focus, so text above the first control and
// below the last one stays reachable with the trackball.
void scroll_top_on_focus(lv_obj_t* obj);
void scroll_end_on_focus(lv_obj_t* obj);
// Error or help line that takes no room while empty.
void msg(lv_obj_t* label, const char* text, lv_color_t c);
// Dims [-] or [+] of a stepper (pass the value label) at the ends of its range.
void stepper_limits(lv_obj_t* value, bool at_min, bool at_max);
// Focus with the visible keyboard ring and bring it into view.
void focus_restore(lv_obj_t* obj);
// Call right after ui::confirm for irreversible actions: red confirm button, focus on "Annuler".
void destructive_confirm();
lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t c);

// ---- pages ----
void build_main();
void build_wifi();
void build_wifi_join();
void build_wifi_api();
void build_radio();
void build_radio_custom();
void build_node();
void build_node_name();
void build_bt();
void build_bt_pin();
void build_display();
void build_gps();
void build_storage();
void build_about();
void build_battery();
void build_sound();
// One line for the sounds: "Volume 6/10 · nuit 22:00-07:00".
void sound_summary(char* out, size_t n);
// One line for the battery: "68 % · ≈ 9 h 20 restantes", "En charge · 72 % · plein dans ≈ 1 h".
void battery_summary(char* out, size_t n);
}  // namespace setui
