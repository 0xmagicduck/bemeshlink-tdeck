// Shared between the radio screens (radio.cpp) and the field survey screens (survey.cpp).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ui/ui.h"
#include "core/mesh_api.h"

namespace radioui {
enum Page { P_HUB, P_PACKETS, P_FILTER, P_DETAIL, P_SIGNAL, P_PICK, P_LINK, P_GPS,
            P_SCAN, P_NEIGH, P_NEIGH_ONE, P_DAY, P_REPORT, P_QR };
void go(Page p);

// widgets (radio.cpp)
lv_obj_t* plain(lv_obj_t* parent);
lv_obj_t* text(lv_obj_t* parent, const char* s, const lv_font_t* f, lv_color_t c);
lv_obj_t* focusable(lv_obj_t* o);
lv_obj_t* chip(lv_obj_t* parent, const char* label, lv_event_cb_t cb);
lv_obj_t* scroll_col(lv_obj_t* root, int pad, int gap);
lv_obj_t* hstack(lv_obj_t* parent, int gap);
lv_obj_t* box(lv_obj_t* parent, bool scrolls);

// formatting
char* dec(char* b, size_t n, double v, int d);
void fmt_ago(char* b, size_t n, uint32_t seconds);
lv_color_t snr_color(float snr);

// Name of the station whose key starts with these bytes; false when unknown. relay: only repeaters
// and room servers (path hops). Several matches: the nearest, followed by the count.
bool hash_name(const uint8_t* h, int n, bool relay, char* out, size_t len);

struct LinkResult { const char* name; int sent, ok; };
bool link_result(LinkResult& out);   // false: no link test run since boot
uint32_t frames_heard();             // since boot
}  // namespace radioui

// The field survey (survey.cpp): repeater scan, neighbours, 24 h history, capture, report.
namespace survey {
void boot();
void on_event(const mesh_api::Event& ev);
void bg();                                       // every main-loop pass
void build(radioui::Page p, lv_obj_t* root);
void refresh(radioui::Page p);                   // about once a second
void leave();                                    // the page's widgets are about to be deleted
void start_scan();
// Hub rows: short value and detail line of each survey tool.
void summary(radioui::Page p, char* value, size_t vn, char* detail, size_t dn);
bool capturing();
void set_capture(bool on);
}  // namespace survey
