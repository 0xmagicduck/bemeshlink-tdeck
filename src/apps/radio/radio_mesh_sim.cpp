// Simulator side of radio_mesh.h: a quarter hour of believable Brussels traffic at start-up, then a
// frame every few seconds, and a repeater that answers most status requests.
#include "radio_mesh.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

uint32_t sim_millis();   // sim/main_sim.cpp
namespace mesh_api { void sim_emit(const Event& ev); }

namespace radio {

static const uint32_t kOffset = 22 * 3600000u;   // the sim starts with most of a day behind it
static int64_t g_fake = -1;                   // clock override while seeding the past
static uint32_t g_seed = 12345;

uint32_t clock_ms() { return g_fake >= 0 ? (uint32_t)g_fake : sim_millis() + kOffset; }
// The simulator's mesh clock is frozen; run one that follows the (possibly rewound) history clock.
uint32_t epoch_now() { return mesh_api::now() - (kOffset + 1000) / 1000 + clock_ms() / 1000; }
uint32_t tx_airtime_total_ms() { return clock_ms() / 72; }   // about 1.4 % duty cycle
int noise_floor_dbm() { return (int)(-116 + 3 * sin(clock_ms() / 5.0e6)); }
int gps_sats_in_view() { return 4; }

static uint32_t rnd() { g_seed = g_seed * 1103515245u + 12345u; return (g_seed >> 8) & 0xFFFF; }

// First byte of the simulator contacts' public keys (mesh_api_sim.cpp: n * 37 + 3).
static uint8_t hash_of(int contact) { return (uint8_t)(contact * 37 + 3); }

static int build(uint8_t* out, int kind) {
  static const char* const names[] = {"BE-BRU-Atomium RPT", "BE-BRU-Flagey RPT", "Marie (Ixelles)",
                                      "BE-BXL-Uccle RPT", "Tom Leuven", "BE-VBR-Zaventem RPT"};
  int i = 0, hops = rnd() % 4;
  static const uint8_t types[] = {4, 5, 5, 3, 2, 5, 4, 8, 0, 1, 3, 5, 9, 11, 6, 7};
  uint8_t type = types[kind % 16];
  uint8_t route = type == 3 || type == 1 || type == 0 ? 2 : (rnd() % 5 == 0 ? 0 : 1);
  if (type == 11) { route = 2; hops = 0; }
  out[i++] = (uint8_t)(route | type << 2);
  if (route == 0) { out[i++] = 0x5A; out[i++] = 0xB3; out[i++] = 0; out[i++] = 0; }
  out[i++] = (uint8_t)hops;
  static const int relays[] = {1, 3, 4, 0};
  for (int h = 0; h < hops; h++) out[i++] = h < 3 ? hash_of(relays[(h + kind) % 4]) : (uint8_t)rnd();
  if (type == 4) {   // advert: key, ts, signature, flags, lat/lon, name
    int who = rnd() % 6;
    for (int k = 0; k < 32; k++) out[i++] = (uint8_t)(who * 29 + k * 7);
    uint32_t ts = 1797600000u - (uint32_t)(rnd() % 600);
    memcpy(out + i, &ts, 4); i += 4;
    for (int k = 0; k < 64; k++) out[i++] = (uint8_t)rnd();
    const char* n = names[who];
    bool rpt = strstr(n, "RPT") != nullptr;
    out[i++] = (uint8_t)((rpt ? 2 : 1) | 0x10 | 0x80);
    int32_t lat = 50846600 + (int32_t)(rnd() % 40000) - 20000, lon = 4352800 + (int32_t)(rnd() % 60000) - 30000;
    memcpy(out + i, &lat, 4); memcpy(out + i + 4, &lon, 4); i += 8;
    memcpy(out + i, n, strlen(n)); i += strlen(n);
  } else if (type == 3) {
    for (int k = 0; k < 4; k++) out[i++] = (uint8_t)rnd();
  } else {
    int n = type == 5 ? 30 + rnd() % 60 : type == 11 ? 10 : 18 + rnd() % 40;
    for (int k = 0; k < n; k++) out[i++] = (uint8_t)rnd();
  }
  return i;
}

static void emit_frame(uint32_t t_ms, int kind) {
  uint8_t raw[200];
  int len = build(raw, kind);
  double t = t_ms / 1000.0;
  mesh_api::Event ev{};
  ev.type = mesh_api::EV_RX_RAW;
  ev.raw = raw;
  ev.raw_len = len;
  ev.rssi = (float)(-96 + 9 * sin(t / 95) + (int)(rnd() % 9) - 4);
  ev.snr = (float)(5 + 4 * sin(t / 95) + ((int)(rnd() % 17) - 8) / 4.0);
  mesh_api::sim_emit(ev);
}

// Status requests answered 300-900 ms later; every fifth one is lost.
static struct { mesh_api::StatusFn fn; void* ctx; uint32_t at; bool ok; } g_req;
static int g_req_n;

bool request_status(const uint8_t*, mesh_api::StatusFn fn, void* ctx) {
  if (g_req.fn) return false;
  bool ok = ++g_req_n % 5 != 3 && !getenv("BML_RADIO_LOCKED");   // a repeater that ignores us
  g_req = {fn, ctx, sim_millis() + (ok ? 300 + rnd() % 600 : 6000), ok};
  return true;
}

// Three repeaters answer a discovery request, one after the other.
static struct { uint32_t at, tag; int contact; float here, there; } g_disc[3];

bool send_discovery(const uint8_t* req, int len) {
  if (len < 6 || getenv("BML_RADIO_QUIET")) return true;
  static const struct { int contact; float here, there; } r[] = {{1, 6.5f, 5.25f}, {3, -2.25f, -4.0f}, {4, 2.0f, 3.5f}};
  for (int i = 0; i < 3; i++) {
    g_disc[i] = {sim_millis() + 700 + 900u * i, 0, r[i].contact, r[i].here, r[i].there};
    memcpy(&g_disc[i].tag, req + 2, 4);
  }
  return true;
}

static void answer_discovery() {
  for (auto& d : g_disc) {
    mesh_api::Contact c;
    if (!d.at || (int32_t)(sim_millis() - d.at) < 0 || !mesh_api::contact_at(d.contact, c)) continue;
    d.at = 0;
    uint8_t p[38] = {0x92, (uint8_t)(int8_t)(d.there * 4)};
    memcpy(p + 2, &d.tag, 4);
    memcpy(p + 6, c.pub_key, 32);
    mesh_api::Event ev{};
    ev.type = mesh_api::EV_CONTROL;
    ev.raw = p;
    ev.raw_len = sizeof p;
    ev.snr = d.here;
    ev.rssi = -95 + d.here;
    mesh_api::sim_emit(ev);
  }
}

void demo_tick() {
  answer_discovery();
  static bool quiet = getenv("BML_RADIO_QUIET") != nullptr;   // empty-state scenes
  if (quiet) return;
  static bool seeded;
  static uint32_t next;
  static int kind;
  if (!seeded) {
    seeded = true;
    for (uint32_t t = 2000; t < kOffset; t += 3000 + rnd() % 6000 + (uint32_t)(7000 * (1 + sin(t / 6.0e6)))) {
      g_fake = t;
      emit_frame(t, kind++);
    }
    g_fake = -1;
    next = clock_ms() + 1500;
  }
  if ((int32_t)(clock_ms() - next) >= 0) {
    emit_frame(clock_ms(), kind++);
    next = clock_ms() + 2500 + rnd() % 4000;
  }
  if (g_req.fn && (int32_t)(sim_millis() - g_req.at) >= 0) {
    auto fn = g_req.fn;
    void* ctx = g_req.ctx;
    bool ok = g_req.ok;
    g_req.fn = nullptr;
    uint8_t d[56] = {};
    uint16_t mv = 4020 - rnd() % 30;
    int16_t nf = -117, rssi = -94, snr4 = (int16_t)(26 - (int)(rnd() % 9));
    uint32_t up = 3 * 86400 + 4 * 3600 + 120;
    memcpy(d, &mv, 2); memcpy(d + 4, &nf, 2); memcpy(d + 6, &rssi, 2);
    memcpy(d + 20, &up, 4); memcpy(d + 42, &snr4, 2);
    if (ok) fn(true, d, sizeof d, ctx);
    else fn(false, nullptr, 0, ctx);
  }
}
}  // namespace radio
