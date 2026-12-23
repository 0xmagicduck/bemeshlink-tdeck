// Shared by network.cpp (app, overview, fetching) and pages.cpp (repeater card, watched repeaters,
// province, prefixes, QR).
#pragma once
#include "core/net.h"
#include "netdata.h"
#include "ui/ui.h"

namespace netapp {

enum View { V_OVERVIEW, V_ALERTS, V_HEARD, V_NEAR, V_REACH, V_WATCH, V_PROV, V_PREFIX, V_CARD, V_BEMESH, V_QR, V_COUNT };

// ---- network.cpp ----
View view();
bool shown();                       // our screen is up
void render(int focus = -2);        // -2 keeps the focused index, -1 = first
void open_view(View v);
void leave_to(const char* app, const char* arg);   // another app, then back to this view
void update_badge();
void url(char* out, size_t n, const char* path);   // <api_base>/api/v1/<path>
bool position(float& lat, float& lon);
bool clock_ok();
const netdata::Directory& directory();
void load_directory();              // fetches the region's repeaters when we have none
bool load_blob(const char* file, void* data, uint32_t size);
void save_blob(const char* file, const void* data, uint32_t size);

lv_obj_t* text(lv_obj_t* parent, const char* s, const lv_font_t* font, lv_color_t c);
lv_obj_t* wrap(lv_obj_t* parent, const char* s, const lv_font_t* font, lv_color_t c);
lv_obj_t* plain(lv_obj_t* parent, lv_flex_flow_t flow);
lv_obj_t* pill(lv_obj_t* parent, const char* s, lv_color_t c);
lv_obj_t* reading_card(lv_obj_t* parent);
lv_obj_t* oneline(lv_obj_t* row);
void row_icon_color(lv_obj_t* row, lv_color_t c);
void row_dot(lv_obj_t* row, lv_color_t c);
lv_color_t status_color(uint8_t s);

// ---- pages.cpp ----
void pages_boot();
void pages_loop();                  // polls the watched repeaters
void pages_build(View v, lv_obj_t* col);
const char* pages_title(View v);
void open_card(const char* pk, const char* name);
void open_qr(const char* title, const char* what);
void open_prov();
void open_prefix();
int watched_down();
void watch_summary(char* out, size_t n);   // the overview row's detail line
// Asks which channel, confirms (the message is public), sends.
void share(const char* text);
}
