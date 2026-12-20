// Host tests for the live network table: who transmitted a frame, and the table's bookkeeping.
// SOURCES: src/apps/map/map_live.cpp src/apps/radio/radio_core.cpp
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "apps/map/map_live.h"

using namespace maplive;

int main() {
  uint8_t id[4];
  // flood (route 1), channel text (type 5): header 0x15; path of two 1-byte hashes: the last relayed it to us
  const uint8_t two_hops[] = {0x15, 0x02, 0xA1, 0xB2, 0xDE, 0xAD, 0xBE, 0xEF};
  assert(heard_from(two_hops, sizeof two_hops, id) == 1 && id[0] == 0xB2);
  // 2-byte hashes (size bits 01), one hop
  const uint8_t wide[] = {0x15, 0x41, 0xC3, 0xD4, 0x01, 0x02};
  assert(heard_from(wide, sizeof wide, id) == 2 && id[0] == 0xC3 && id[1] == 0xD4);
  // advert (type 4) heard without a relay: the author's key
  uint8_t advert[2 + 101] = {0x11, 0x00, 0x77, 0x88, 0x99, 0xAA};
  assert(heard_from(advert, sizeof advert, id) == 4 && id[0] == 0x77 && id[3] == 0xAA);
  // a text heard without a relay, a direct-routed packet (route 2), garbage: unknown
  const uint8_t plain[] = {0x15, 0x00, 0x01, 0x02, 0x03};
  const uint8_t direct[] = {0x16, 0x01, 0xA1, 0x01, 0x02};
  assert(heard_from(plain, sizeof plain, id) == 0 && heard_from(direct, sizeof direct, id) == 0);
  assert(heard_from(plain, 1, id) == 0);

  // the table: one entry per station, refreshed in place, the oldest replaced when full
  note(two_hops, sizeof two_hops, 6.5f, 1000);
  note(two_hops, sizeof two_hops, -3.0f, 2000);
  note(plain, sizeof plain, 1, 2500);
  assert(count(3000) == 1 && version() == 2);
  const Heard* h = table();
  int found = 0;
  for (int i = 0; i < MAX; i++)
    if (h[i].count) { found++; assert(h[i].count == 2 && h[i].id[0] == 0xB2 && h[i].snr == -3.0f && h[i].at_ms == 2000); }
  assert(found == 1);
  for (int i = 0; i < MAX + 3; i++) {   // 27 other stations: B2 (the oldest) is pushed out
    uint8_t f[] = {0x15, 0x01, (uint8_t)i, 0x00};
    note(f, sizeof f, 0, 3000 + i);
  }
  for (int i = 0; i < MAX; i++) assert(h[i].count && h[i].id[0] != 0xB2);
  assert(count(4000) == MAX && count(4000 + KEEP_MS) == 0);
  printf("map live ok\n");
  return 0;
}
