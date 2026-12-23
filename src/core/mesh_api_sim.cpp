// Simulator mesh: a believable Brussels neighbourhood so screens can be designed with real-looking data.
#include "mesh_api.h"
#include <string.h>
#include <stdio.h>
#include <time.h>

namespace mesh_api {

static Contact g_contacts[16];
static int g_ncontacts;
static Channel g_channels[8];
static int g_nchannels;
static SelfInfo g_self;
static RadioStats g_radio{869.618f, 62.5f, 8, 8, 22, -92.f, 7.25f, 1834, 412, 3};
struct Sub { Listener fn; void* ctx; };
static Sub g_subs[12];

static void add_contact(const char* name, uint8_t type, int8_t hops, int ago, double lat, double lon, bool fav) {
  Contact& c = g_contacts[g_ncontacts];
  memset(&c, 0, sizeof c);
  for (int i = 0; i < 32; i++) c.pub_key[i] = (uint8_t)(g_ncontacts * 37 + i * 11 + 3);
  snprintf(c.name, sizeof c.name, "%s", name);
  c.type = type; c.path_len = hops; c.favourite = fav;
  c.last_heard = c.last_advert = now() - ago;
  c.lat_e6 = (int32_t)(lat * 1e6); c.lon_e6 = (int32_t)(lon * 1e6);
  g_ncontacts++;
}

static void init() {
  static bool done;
  if (done) return;
  done = true;
  snprintf(g_self.name, sizeof g_self.name, "Arborisis T-Deck");
  for (int i = 0; i < 32; i++) g_self.pub_key[i] = (uint8_t)(0xA0 + i);
  g_self.lat = 50.8466; g_self.lon = 4.3528; g_self.ble_pin = 482913;
  add_contact("Marie (Ixelles)", TYPE_CHAT, 1, 120, 50.8333, 4.3667, true);
  add_contact("BE-BRU-Atomium RPT", TYPE_REPEATER, 0, 300, 50.8949, 4.3415, false);
  add_contact("Tom Leuven", TYPE_CHAT, 3, 3600, 50.8798, 4.7005, false);
  add_contact("BE-BRU-Flagey RPT", TYPE_REPEATER, 1, 900, 50.8275, 4.3720, false);
  add_contact("Room Bxl Mesh", TYPE_ROOM, 2, 7200, 50.85, 4.35, false);
  add_contact("Sophie", TYPE_CHAT, -1, 86400 * 2, 0, 0, false);
  const char* ch[] = {"Public", "#belgium", "#brussels", "#brumesh-wardrive"};
  for (int i = 0; i < 4; i++) { g_channels[i].idx = i; snprintf(g_channels[i].name, 32, "%s", ch[i]); }
  g_nchannels = 4;
}

void subscribe(Listener fn, void* ctx) { for (auto& s : g_subs) if (!s.fn) { s = {fn, ctx}; return; } }
static void emit(const Event& ev) { for (auto& s : g_subs) if (s.fn) s.fn(ev, s.ctx); }

SelfInfo self() { init(); return g_self; }
void set_name(const char* n) { init(); snprintf(g_self.name, sizeof g_self.name, "%s", n); }
void set_position(double lat, double lon) { g_self.lat = lat; g_self.lon = lon; }
void send_advert(bool) {}
RadioStats radio() { return g_radio; }
void set_radio(float f, float bw, uint8_t sf, uint8_t cr, int8_t tx) { g_radio.freq_mhz = f; g_radio.bw_khz = bw; g_radio.sf = sf; g_radio.cr = cr; g_radio.tx_power_dbm = tx; }
uint32_t now() { return 1797600000u; }   // 2026-12-20 12:00 UTC, fixed so screenshots are stable

int contact_count() { init(); return g_ncontacts; }
bool contact_at(int i, Contact& out) { init(); if (i < 0 || i >= g_ncontacts) return false; out = g_contacts[i]; return true; }
bool contact_find(const uint8_t* p, int n, Contact& out) {
  init();
  for (int i = 0; i < g_ncontacts; i++) if (memcmp(g_contacts[i].pub_key, p, n) == 0) { out = g_contacts[i]; return true; }
  return false;
}
bool contact_remove(const uint8_t k[32]) {
  for (int i = 0; i < g_ncontacts; i++) if (!memcmp(g_contacts[i].pub_key, k, 32)) { g_contacts[i] = g_contacts[--g_ncontacts]; return true; }
  return false;
}
bool contact_set_favourite(const uint8_t k[32], bool f) {
  for (int i = 0; i < g_ncontacts; i++) if (!memcmp(g_contacts[i].pub_key, k, 32)) { g_contacts[i].favourite = f; return true; }
  return false;
}
bool contact_reset_path(const uint8_t k[32]) {
  for (int i = 0; i < g_ncontacts; i++) if (!memcmp(g_contacts[i].pub_key, k, 32)) { g_contacts[i].path_len = -1; return true; }
  return false;
}
int channel_count() { init(); return g_nchannels; }
bool channel_at(int i, Channel& out) { init(); if (i < 0 || i >= g_nchannels) return false; out = g_channels[i]; return true; }
bool channel_add(const char* name, const char*) {
  if (g_nchannels >= 8) return false;
  g_channels[g_nchannels].idx = g_nchannels; snprintf(g_channels[g_nchannels].name, 32, "%s", name); g_nchannels++;
  return true;
}
bool channel_remove(uint8_t idx) {
  for (int i = 0; i < g_nchannels; i++) if (g_channels[i].idx == idx) { g_channels[i] = g_channels[--g_nchannels]; return true; }
  return false;
}
bool send_direct(const uint8_t k[32], const char*, uint8_t, uint32_t& ack, uint32_t& t) {
  static uint32_t next = 1000; ack = next++; t = 6000; (void)k; return true;
}
bool send_channel(uint8_t, const char*) { return true; }
bool send_control(const uint8_t*, int) { return true; }
bool request_status(const uint8_t*, StatusFn fn, void* ctx) {
  static const uint8_t blob[56] = {0};
  fn(true, blob, sizeof blob, ctx);
  return true;
}
bool request_telemetry(const uint8_t*, StatusFn fn, void* ctx) {
  // ch1: 4.02 V, 21.5 °C, 48 %, 1013.2 hPa, GPS 50.8466 4.3528 56 m; then the zero padding.
  static const uint8_t lpp[] = {1, 116, 0x01, 0x92, 1, 103, 0x00, 0xD7, 2, 104, 96, 2, 115, 0x27, 0x94,
                                3, 136, 0x07, 0xC2, 0x32, 0x00, 0xAA, 0x08, 0x00, 0x15, 0xE0, 0, 0, 0};
  fn(true, lpp, sizeof lpp, ctx);
  return true;
}
bool discover_path(const uint8_t* key, StatusFn fn, void* ctx) {
  for (int i = 0; i < g_ncontacts; i++)
    if (!memcmp(g_contacts[i].pub_key, key, 32) && g_contacts[i].path_len < 0) g_contacts[i].path_len = 2;
  return request_telemetry(key, fn, ctx);
}
int contact_max() { return 350; }
bool contact_add(const Contact& c) {
  init();
  Contact x;
  if (contact_find(c.pub_key, 32, x)) return true;
  if (g_ncontacts >= (int)(sizeof g_contacts / sizeof g_contacts[0])) return false;
  g_contacts[g_ncontacts] = c;
  g_contacts[g_ncontacts].path_len = -1;
  g_contacts[g_ncontacts++].last_heard = now();
  return true;
}
int contact_path(const uint8_t* key, uint8_t* out, int cap, int& hash_bytes) {
  Contact c;
  if (!contact_find(key, 32, c) || c.path_len < 0) return -1;
  // the scene's repeaters (their keys start 0x28 and 0x72), then unknown ones
  static const uint8_t hops[8] = {0x28, 0x72, 0x5c, 0x91, 0x0d, 0xe4, 0x3b, 0xa7};
  hash_bytes = 1;
  int n = c.path_len < 8 && c.path_len <= cap ? c.path_len : 0;
  memcpy(out, hops, n);
  return n;
}
void loop() {}

// Simulator hook: play an event to every listener (used by sim scenes).
void sim_emit(const Event& ev) { emit(ev); }
}  // namespace mesh_api
