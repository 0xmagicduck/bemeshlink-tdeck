// Nodes app on the real node: traces, logins and contact sharing through MyMesh.
#include <Arduino.h>
#include "nodes_mesh.h"
#include "nodes_logic.h"
#include "core/mesh_bridge.h"

namespace nodes_mesh {

struct PendingLogin { uint8_t key[4]; LoginFn fn; void* ctx; uint32_t until; };
static PendingLogin g_login;
static bool (*g_prev_tap)(const ContactInfo&, const uint8_t*, uint8_t);

// Chained in front of mesh_api's response tap: takes the login reply it is waiting for.
static bool response_tap(const ContactInfo& c, const uint8_t* data, uint8_t len) {
  if (g_prev_tap && g_prev_tap(c, data, len)) return true;   // tag-matched: never mistaken for a login
  // Status replies are 4 + 48..56 bytes; login replies are short. Leave anything long alone.
  if (g_login.fn && len >= 5 && len < 4 + 48 && memcmp(g_login.key, c.id.pub_key, 4) == 0) {
    bool ok = false, admin = false;
    if (len >= 6 && memcmp(&data[4], "OK", 2) == 0) ok = true;                  // legacy repeater reply
    else if (data[4] == RESP_SERVER_LOGIN_OK) {
      ok = true;
      admin = len > 6 && data[6] == 1;   // a room server says 2 for a guest
      if (len > 5 && data[5]) MeshApiBridge::start_connection(c, (uint16_t)data[5] * 16);   // as MyMesh does
    }
    LoginFn fn = g_login.fn;
    g_login.fn = nullptr;
    fn(ok, admin, false, g_login.ctx);
    return true;
  }
  return false;
}

void boot() {
  g_prev_tap = mesh_response_tap;
  mesh_response_tap = response_tap;
}

void loop() {
  if (g_login.fn && (int32_t)(millis() - g_login.until) > 0) {
    LoginFn fn = g_login.fn;
    g_login.fn = nullptr;
    fn(false, false, true, g_login.ctx);
  }
}

int contact_count() { return mesh_api::contact_count(); }
bool contact_at(int i, mesh_api::Contact& out) { return mesh_api::contact_at(i, out); }
bool contact_find(const uint8_t* p, int n, mesh_api::Contact& out) { return mesh_api::contact_find(p, n, out); }

TraceErr trace(const uint8_t key[32], uint32_t& tag, uint32_t& timeout_ms) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  if (!c) return TRACE_NO_CONTACT;
  if (c->out_path_len == OUT_PATH_UNKNOWN) return TRACE_NO_PATH;
  int hops = c->out_path_len & 63, hb = (c->out_path_len >> 6) + 1;
  uint8_t path[nodes::TRACE_MAX * 2];
  int n = nodes::trace_path(c->out_path, hops, hb, key, c->type == ADV_TYPE_REPEATER, path, sizeof path);
  if (n == 0) return TRACE_NOTHING;
  if (n < 0 || n >= MAX_PACKET_PAYLOAD - 15) return TRACE_TOO_LONG;
  int sz = nodes::trace_size_code(hb);
  tag = esp_random();
  mesh::Packet* pkt = m.createTrace(tag, 0, (uint8_t)sz);
  if (!pkt) return TRACE_SEND_FAILED;
  m.sendDirect(pkt, path, (uint8_t)n);
  // Each hop waits for a quiet channel before repeating; ~2.5 s per hop on the EU narrow preset.
  timeout_ms = 4000 + 2500u * (uint32_t)(n >> sz);
  return TRACE_OK;
}

bool request_status(const uint8_t key[32], mesh_api::StatusFn fn, void* ctx) {
  return mesh_api::request_status(key, fn, ctx);
}

bool login(const uint8_t key[32], const char* password, LoginFn fn, void* ctx) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  if (!c || g_login.fn) return false;
  uint32_t est = 0;
  if (m.sendLogin(*c, password, est) == MSG_SEND_FAILED) return false;
  memcpy(g_login.key, key, 4);
  g_login.fn = fn;
  g_login.ctx = ctx;
  g_login.until = millis() + est + 6000;
  return true;
}

void login_cancel() { g_login.fn = nullptr; }

bool send_cli(const uint8_t key[32], const char* command, uint32_t& timeout_ms) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  if (!c) return false;
  return m.sendCommandData(*c, m.getRTCClock()->getCurrentTimeUnique(), 0, TXT_TYPE_CLI_DATA, command, timeout_ms) != MSG_SEND_FAILED;
}

bool share_zero_hop(const uint8_t key[32]) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  return c && m.shareContactZeroHop(*c);
}

}  // namespace nodes_mesh
