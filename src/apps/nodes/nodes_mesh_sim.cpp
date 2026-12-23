// Simulator twin of nodes_mesh_device.cpp: believable replies after a short delay.
#include "nodes_mesh.h"
#include "nodes_logic.h"
#include "core/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mesh_api { void sim_emit(const Event& ev); }

namespace nodes_mesh {

// ---- contacts: the shared Brussels scene, plus a crowd of 344 when BML_NODES_MANY is set ----
static mesh_api::Contact* g_crowd;
static int g_ncrowd = -1;

static void make_crowd() {
  if (g_ncrowd >= 0) return;
  g_ncrowd = 0;
  if (!getenv("BML_NODES_MANY")) return;
  static const char* towns[] = {"Anderlecht", "Etterbeek", "Forest", "Ganshoren", "Jette", "Laeken",
                                "Schaerbeek", "Uccle", "Watermael", "Woluwe", "Evere", "Auderghem"};
  static const char* first[] = {"Julie", "Lucas", "Emma", "Noah", "Léa", "Arthur", "Chloé", "Louis",
                                "Zoé", "Victor", "Inès", "Hugo"};
  g_ncrowd = 344;
  g_crowd = (mesh_api::Contact*)calloc(g_ncrowd, sizeof(mesh_api::Contact));
  uint32_t now = mesh_api::now();
  for (int i = 0; i < g_ncrowd; i++) {
    mesh_api::Contact& c = g_crowd[i];
    uint32_t h = (uint32_t)i * 2654435761u;
    for (int k = 0; k < 32; k++) c.pub_key[k] = (uint8_t)(h >> (k % 4 * 8)) ^ (uint8_t)(k * 29 + i);
    c.type = i % 5 == 0 ? mesh_api::TYPE_REPEATER : i % 23 == 0 ? mesh_api::TYPE_ROOM : i % 31 == 0 ? mesh_api::TYPE_SENSOR : mesh_api::TYPE_CHAT;
    if (c.type == mesh_api::TYPE_REPEATER) snprintf(c.name, sizeof c.name, "BE-BRU-%s %02d", towns[i % 12], i % 97);
    else if (c.type == mesh_api::TYPE_ROOM) snprintf(c.name, sizeof c.name, "Salon %s", towns[i % 12]);
    else if (c.type == mesh_api::TYPE_SENSOR) snprintf(c.name, sizeof c.name, "Météo %s", towns[i % 12]);
    else snprintf(c.name, sizeof c.name, "%s (%s)", first[i % 12], towns[(i / 12) % 12]);
    c.path_len = (int8_t)(i % 7 == 0 ? -1 : i % 4);
    c.last_heard = c.last_advert = now - 600 - (h % (86400 * 9));
    if (i % 3) { c.lat_e6 = 50780000 + (int32_t)(h % 140000); c.lon_e6 = 4280000 + (int32_t)((h >> 8) % 180000); }
  }
}

int contact_count() { make_crowd(); return mesh_api::contact_count() + g_ncrowd; }
bool contact_at(int i, mesh_api::Contact& out) {
  make_crowd();
  int base = mesh_api::contact_count();
  if (i < base) return mesh_api::contact_at(i, out);
  if (i - base >= g_ncrowd) return false;
  out = g_crowd[i - base];
  return true;
}

// ---- delayed replies ----
static uint32_t g_trace_due, g_trace_tag;
static uint8_t g_trace_path[nodes::TRACE_MAX];
static int g_trace_len;
static uint32_t g_status_due;
static mesh_api::StatusFn g_status_fn;
static void* g_status_ctx;
static bool g_status_room;
static uint32_t g_login_due;
static uint32_t g_cli_due;
static uint8_t g_cli_key[32];
static const char* g_cli_reply;
static LoginFn g_login_fn;
static void* g_login_ctx;
static bool g_login_ok, g_login_admin;

static void put16(uint8_t* p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = v >> (8 * i); }

void boot() {}

void loop() {
  uint32_t now = sys::millis();
  static bool announced;   // BML_NODES_NEW: a repeater is discovered 2 s in
  if (!announced && now > 3000 && getenv("BML_NODES_NEW")) {
    announced = true;
    static mesh_api::Contact c;
    memset(&c, 0, sizeof c);
    snprintf(c.name, sizeof c.name, "BE-BRU-Cinquantenaire");
    c.pub_key[0] = 0xC1; c.pub_key[1] = 0x9A;
    c.type = mesh_api::TYPE_REPEATER;
    mesh_api::Event ev{};
    ev.type = mesh_api::EV_CONTACT; ev.contact = &c; ev.is_new = true; ev.hops = 2;
    mesh_api::sim_emit(ev);
  }
  if (g_trace_due && (int32_t)(now - g_trace_due) >= 0) {
    g_trace_due = 0;
    uint8_t raw[96];
    int i = 0;
    raw[i++] = (9 << 2) | 2;
    raw[i++] = (uint8_t)g_trace_len;
    static const int8_t snr[] = {38, 22, -14, 9, 30, 41, 6, 18};
    for (int k = 0; k < g_trace_len; k++) raw[i++] = (uint8_t)snr[k % 8];
    put32(raw + i, g_trace_tag); i += 4;
    put32(raw + i, 0); i += 4;
    raw[i++] = 0;
    memcpy(raw + i, g_trace_path, g_trace_len); i += g_trace_len;
    mesh_api::Event ev{};
    ev.type = mesh_api::EV_RX_RAW; ev.raw = raw; ev.raw_len = i; ev.snr = 8.25f; ev.rssi = -71;
    mesh_api::sim_emit(ev);
  }
  if (g_status_fn && (int32_t)(now - g_status_due) >= 0) {
    uint8_t d[56] = {0};
    put16(d, 4087); put16(d + 2, 0); put16(d + 4, (uint16_t)-114); put16(d + 6, (uint16_t)-92);
    put32(d + 8, 48211); put32(d + 12, 17544); put32(d + 16, 4380); put32(d + 20, 6 * 86400 + 5 * 3600 + 1320);
    put32(d + 24, 12207); put32(d + 28, 5337); put32(d + 32, 38410); put32(d + 36, 9801);
    put16(d + 40, 0); put16(d + 42, (uint16_t)(int16_t)29); put16(d + 44, 41); put16(d + 46, 1288);
    int len = 56;
    if (g_status_room) { put16(d + 48, 128); put16(d + 50, 117); len = 52; }
    else { put32(d + 48, 21960); put32(d + 52, 214); }
    mesh_api::StatusFn fn = g_status_fn;
    g_status_fn = nullptr;
    fn(true, d, len, g_status_ctx);
  }
  if (g_cli_due && (int32_t)(now - g_cli_due) >= 0) {
    g_cli_due = 0;
    mesh_api::Contact c;
    if (nodes_mesh::contact_find(g_cli_key, 32, c)) {
      mesh_api::Event ev{};
      ev.type = mesh_api::EV_CLI_REPLY; ev.contact = &c; ev.text = g_cli_reply;
      mesh_api::sim_emit(ev);
    }
  }
  if (g_login_fn && (int32_t)(now - g_login_due) >= 0) {
    LoginFn fn = g_login_fn;
    g_login_fn = nullptr;
    fn(g_login_ok, g_login_admin, false, g_login_ctx);
  }
}

bool contact_find(const uint8_t* p, int n, mesh_api::Contact& c) {
  for (int i = 0; i < contact_count(); i++)
    if (nodes_mesh::contact_at(i, c) && !memcmp(c.pub_key, p, n)) return true;
  return false;
}
static bool find(const uint8_t key[32], mesh_api::Contact& c) { return nodes_mesh::contact_find(key, 32, c); }

TraceErr trace(const uint8_t key[32], uint32_t& tag, uint32_t& timeout_ms) {
  mesh_api::Contact c;
  if (!find(key, c)) return TRACE_NO_CONTACT;
  if (c.path_len < 0) return TRACE_NO_PATH;
  // The simulated path goes through the scene's repeaters (keys start 0x28 and 0x72).
  uint8_t hops[8] = {0x28, 0x72, 0x5c, 0x91, 0x0d, 0xe4, 0x3b, 0xa7};
  int n = nodes::trace_path(hops, c.path_len, 1, key, c.type == mesh_api::TYPE_REPEATER, g_trace_path, sizeof g_trace_path);
  if (n == 0) return TRACE_NOTHING;
  if (n < 0) return TRACE_TOO_LONG;
  g_trace_len = n;
  tag = g_trace_tag = 0x5EED0000u + n;
  timeout_ms = 4000 + 2500u * n;
  g_trace_due = sys::millis() + (getenv("BML_NODES_TRACE_LOST") ? 0x7FFFFFFF : 1400);
  return TRACE_OK;
}

bool request_status(const uint8_t key[32], mesh_api::StatusFn fn, void* ctx) {
  mesh_api::Contact c;
  if (!find(key, c)) return false;
  g_status_room = c.type == mesh_api::TYPE_ROOM;
  g_status_fn = fn;
  g_status_ctx = ctx;
  g_status_due = sys::millis() + 1200;
  return true;
}

bool login(const uint8_t key[32], const char* password, LoginFn fn, void* ctx) {
  (void)key;
  // sim scenes test the refusal with "faux"; BML_RADIO_LOCKED = a repeater that wants a password
  g_login_ok = strcmp(password, "faux") != 0 && !(getenv("BML_RADIO_LOCKED") && !*password);
  g_login_admin = strcmp(password, "admin") == 0;
  g_login_fn = fn;
  g_login_ctx = ctx;
  g_login_due = sys::millis() + 900;
  return true;
}

void login_cancel() { g_login_fn = nullptr; }

bool send_cli(const uint8_t key[32], const char* command, uint32_t& timeout_ms) {
  timeout_ms = 3000;
  memcpy(g_cli_key, key, 32);
  if (!strcmp(command, "reboot")) return true;   // a rebooting node never answers
  g_cli_reply = !strcmp(command, "neighbors") ? "a31f09c2:118:7.5\n5c91de40:902:-3.25" :
                !strcmp(command, "ver") ? "v1.19.0 (Build: 12-Dec-2026)" :
                !strcmp(command, "clock sync") ? "OK - clock set: 14:00 - 20/12/2026 UTC" : "OK";
  g_cli_due = sys::millis() + 800;
  return true;
}

bool share_zero_hop(const uint8_t*) { return true; }

}  // namespace nodes_mesh
