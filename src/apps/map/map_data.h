// What the map draws over the tiles: mesh contacts with a position, the bemeshlink.app repeaters
// (fetched over Wi-Fi, cached on the SD card for offline use) and the wardrive trail. No LVGL.
#pragma once
#include <stdint.h>
#include "map_core.h"

namespace mapdata {

struct Contact {
  float lat, lon;
  uint8_t type;            // mesh_api::ContactType
  char name[32];
  uint8_t key[32];
  uint32_t last_heard;
};

void refresh_contacts();                  // snapshot of mesh_api contacts that have a position
int contact_count();
const Contact* contacts();

// bemeshlink.app nodes (Belgian repeaters and rooms with their health)
void net_load_cache();                    // last list saved on the SD card, if any
void net_refresh();                       // fetches when online and the list is stale (10 min)
int net_count();
const mapcore::Node* net_nodes();
bool net_loading();
bool net_error();                         // the last fetch failed
uint32_t net_fetched_at();                // mesh clock epoch of the list, 0 if none

void trail_load();                        // /wardrive/trail.csv from flash, else from the SD card
void trail_free();
bool trail_changed();                     // the session wrote to the file since trail_load(): one stat
int trail_count();
const mapcore::TrailPoint* trail();
uint32_t trail_gen();                     // changes when loaded points change place; appends keep it

bool take_dirty();                        // something changed since the last call: redraw
void mark_dirty();
}  // namespace mapdata
