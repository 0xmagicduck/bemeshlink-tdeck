// Simulator stand-in: a drive heading north-east from the Grand-Place at 9 m/s, and three repeaters
// (two of them in the simulator's contacts) that echo pings and answer discoveries a moment later.
// BML_WD environment variable, comma-separated: "nofix" (no GPS), "quiet" (nobody answers),
// "offline" (Wi-Fi off), "parked" (no movement), "back" (turns round after 100 s and drives back down the
// same road), "keep" (keep the queue and trail of the last run).
#include "wardrive_mesh.h"
#include "wd_core.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace mesh_api { void sim_emit(const Event& ev); }

namespace wd_mesh {

static bool flag(const char* f) { const char* e = getenv("BML_WD"); return e && strstr(e, f); }

static void init() {
  static bool done;
  if (done) return;
  done = true;
  if (!flag("keep")) system("rm -rf '" SIM_DIR "/out/fs/wardrive'");
  mkdir(SIM_DIR "/out", 0755);
  mkdir(SIM_DIR "/out/fs", 0755);
  mkdir(SIM_DIR "/out/fs/wardrive", 0755);
  if (flag("offline")) net::set_enabled(false);
}

struct Pending { uint32_t at; mesh_api::EventType type; uint8_t b[48]; int len; float snr, rssi; };
static Pending g_q[16];
static int g_n;
static uint8_t g_sent[32];
static int g_sent_len, g_pings;

static void later(uint32_t ms, mesh_api::EventType t, const uint8_t* b, int len, float snr, float rssi) {
  if (g_n >= 16) return;
  Pending& p = g_q[g_n++];
  p.at = sys::millis() + ms; p.type = t; memcpy(p.b, b, len); p.len = len; p.snr = snr; p.rssi = rssi;
}

// A relayed copy of our ping: path = hops (first = the repeater that heard us).
static void echo(uint32_t ms, const uint8_t* hops, int n, float snr) {
  uint8_t f[48];
  int i = 0;
  f[i++] = (wd::PT_GRP_TXT << 2) | wd::ROUTE_FLOOD;
  f[i++] = (uint8_t)n;
  memcpy(f + i, hops, n); i += n;
  memcpy(f + i, g_sent, g_sent_len); i += g_sent_len;
  later(ms, mesh_api::EV_RX_RAW, f, i, snr, -96 + snr);
}

static void key_of(int contact, uint8_t out[32]) {
  mesh_api::Contact c;
  if (mesh_api::contact_at(contact, c)) memcpy(out, c.pub_key, 32);
  else for (int j = 0; j < 32; j++) out[j] = (uint8_t)(0xC7 + j);
}

int send_ping(const char*, uint8_t* payload, int max) {
  init();
  g_sent_len = max < 22 ? max : 22;
  for (int i = 0; i < g_sent_len; i++) g_sent[i] = (uint8_t)(rand() & 0xFF);
  memcpy(payload, g_sent, g_sent_len);
  int k = g_pings++;
  if (flag("quiet")) return g_sent_len;
  uint8_t atomium[32], flagey[32];
  key_of(1, atomium); key_of(3, flagey);
  const uint8_t a = atomium[0], f = flagey[0], x = 0xC7;
  switch (k % 4) {
    case 0: { uint8_t p1[] = {a}; echo(1300, p1, 1, 7.25f); uint8_t p2[] = {f, a}; echo(2600, p2, 2, 2.5f); break; }
    case 1: {
      uint8_t p1[] = {f}; echo(1800, p1, 1, -3.5f);
      // someone else's message relayed by the Atomium: heard in passing (an RX item)
      uint8_t o[] = {(wd::PT_GRP_TXT << 2) | wd::ROUTE_FLOOD, 2, x, a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
      later(5200, mesh_api::EV_RX_RAW, o, sizeof o, 4.75f, -93);
      break;
    }
    case 2: break;   // nobody heard this one
    default: { uint8_t p1[] = {a}; echo(1100, p1, 1, 9.0f); uint8_t p2[] = {x}; echo(2100, p2, 1, -8.75f);
               uint8_t p3[] = {f}; echo(3200, p3, 1, 1.25f); break; }
  }
  return g_sent_len;
}

bool send_discovery(const uint8_t* req, int len) {
  init();
  if (len < 6 || flag("quiet") || g_pings % 4 == 3) return true;   // the silent ping stays silent
  uint8_t ans[38];
  ans[0] = 0x92;
  memcpy(ans + 2, req + 2, 4);
  key_of(1, ans + 6);
  ans[1] = (uint8_t)(int8_t)(5.25f * 4);
  later(2400, mesh_api::EV_CONTROL, ans, sizeof ans, 6.5f, -91);
  if (g_pings % 2) {
    key_of(3, ans + 6);
    ans[1] = (uint8_t)(int8_t)(-4.0f * 4);
    later(4700, mesh_api::EV_CONTROL, ans, sizeof ans, -2.25f, -104);
  }
  return true;
}

uint32_t random32() { return ((uint32_t)rand() << 16) ^ (uint32_t)rand(); }

gps::Fix fix() {
  init();
  gps::Fix f = gps::fix();
  if (flag("nofix")) { f.valid = false; f.sats = 2; return f; }
  double t = flag("parked") ? 0 : sys::millis() / 1000.0;
  f.speed_kmh = flag("parked") ? 4.3f : 32.4f;   // parked: the jitter the device reads from 2 s fixes
  if (flag("back") && t > 100) t = t < 200 ? 200 - t : 0;
  f.lat += t * 9 * 0.7071 / 111195.0;              // 9 m/s towards the north-east
  f.lon += t * 9 * 0.7071 / (111195.0 * 0.6312);   // cos(50.85 deg)
  f.epoch = 1797600000u + sys::millis() / 1000;
  return f;
}

void poll() {
  init();
  uint32_t now = sys::millis();
  for (int i = 0; i < g_n;) {
    if ((int32_t)(now - g_q[i].at) < 0) { i++; continue; }
    Pending p = g_q[i];
    g_q[i] = g_q[--g_n];
    mesh_api::Event ev{};
    ev.type = p.type; ev.raw = p.b; ev.raw_len = p.len; ev.snr = p.snr; ev.rssi = p.rssi;
    mesh_api::sim_emit(ev);
  }
}
}  // namespace wd_mesh
