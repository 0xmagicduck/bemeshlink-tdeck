#include "map_live.h"
#include "apps/radio/radio_core.h"
#include <string.h>

namespace maplive {

static Heard g_tab[MAX];
static uint32_t g_version;

int heard_from(const uint8_t* raw, int len, uint8_t id[4]) {
  radio::Frame f;
  if (!radio::decode(raw, len, f) || !radio::is_flood(f.route)) return 0;
  if (f.hops > 0) {
    memcpy(id, f.path + (f.hops - 1) * f.hash_size, f.hash_size);
    return f.hash_size;
  }
  if (f.type == radio::PT_ADVERT && f.payload_len >= 32) {
    memcpy(id, f.payload, 4);
    return 4;
  }
  return 0;
}

void note(const uint8_t* raw, int len, float snr, uint32_t now) {
  uint8_t id[4];
  int n = heard_from(raw, len, id);
  if (!n) return;
  Heard* slot = nullptr;
  for (auto& h : g_tab) {
    // an advert's 4 bytes and a path's 1 byte may name the same station: they stay separate
    // entries, and the map resolves both to the same marker
    if (h.count && h.id_len == n && memcmp(h.id, id, n) == 0) { slot = &h; break; }
    if (!slot || !h.count || (slot->count && h.at_ms < slot->at_ms)) slot = &h;   // empty, else the oldest
  }
  if (!slot->count || slot->id_len != n || memcmp(slot->id, id, n) != 0) {
    memset(slot, 0, sizeof *slot);
    memcpy(slot->id, id, n);
    slot->id_len = (uint8_t)n;
  }
  if (slot->count < 0xFFFF) slot->count++;
  slot->snr = snr;
  slot->at_ms = now;
  g_version++;
}

const Heard* table() { return g_tab; }
int count(uint32_t now) {
  int n = 0;
  for (auto& h : g_tab) n += h.count && now - h.at_ms < KEEP_MS;
  return n;
}
uint32_t version() { return g_version; }
}  // namespace maplive
