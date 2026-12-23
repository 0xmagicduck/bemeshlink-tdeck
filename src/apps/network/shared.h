// What other apps (Merle) may ask the Réseau app: names behind key prefixes and my province.
#pragma once
#include "netdata.h"

namespace network_data {
const netdata::DirEntry* lookup(uint32_t id);   // nullptr when the repeater is not in the region's list
const char* home_area();                        // "" while unknown
}
