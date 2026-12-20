// Shared between the map view (map.cpp) and the offline maps screen (map_offline.cpp).
#pragma once
#include <lvgl.h>

namespace mapapp {
// A full-screen panel over the map (the map keeps its state underneath). Focus moves to it.
lv_obj_t* panel_open();
void panel_close(lv_obj_t* panel);   // deletes it and gives focus back to the map
void center_on(double lat, double lon, int z);

// Offline maps screen (map_offline.cpp)
void offline_open();
bool offline_back();   // true when it handled back (closed a sub-screen); false: close it entirely
void offline_close();
void offline_tick();   // 4 Hz while open: progress, card state
bool offline_is_open();
}  // namespace mapapp
