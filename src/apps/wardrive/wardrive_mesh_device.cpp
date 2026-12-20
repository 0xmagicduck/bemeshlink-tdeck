// Wardrive radio access on the device: pings built like BaseChatMesh::sendGroupMessage, but on a channel
// derived from its name, so the user's channel list stays untouched.
#include <Arduino.h>
#include "wardrive_mesh.h"
#include "core/mesh_api.h"
#include "core/mesh_bridge.h"

namespace wd_mesh {

static mesh::GroupChannel g_ch;
static bool g_ch_ready;

static void channel() {
  if (g_ch_ready) return;
  // #hashtag channel: secret = sha256(name)[0..15], hash = sha256(secret)[0] (see BaseChatMesh::setChannel)
  uint8_t h[32];
  mesh::Utils::sha256(h, sizeof h, (const uint8_t*)CHANNEL, strlen(CHANNEL));
  memset(g_ch.secret, 0, sizeof g_ch.secret);
  memcpy(g_ch.secret, h, 16);
  mesh::Utils::sha256(g_ch.hash, sizeof g_ch.hash, g_ch.secret, 16);
  g_ch_ready = true;
}

int send_ping(const char* text, uint8_t* payload, int max) {
  channel();
  MyMesh& m = MeshApiBridge::mesh();
  uint8_t temp[5 + MAX_TEXT_LEN + 32];
  uint32_t ts = m.getRTCClock()->getCurrentTimeUnique();
  memcpy(temp, &ts, 4);
  temp[4] = 0;   // TXT_TYPE_PLAIN
  int n = snprintf((char*)temp + 5, MAX_TEXT_LEN, "%s: %s", MeshApiBridge::prefs().node_name, text);
  if (n <= 0) return 0;
  if (n >= MAX_TEXT_LEN) n = MAX_TEXT_LEN - 1;
  mesh::Packet* pkt = m.createGroupDatagram(PAYLOAD_TYPE_GRP_TXT, g_ch, temp, 5 + n);
  if (!pkt) return 0;
  int len = pkt->payload_len < max ? pkt->payload_len : max;
  memcpy(payload, pkt->payload, len);
  MeshApiBridge::send_flood_scoped(pkt);
  return len;
}

bool send_discovery(const uint8_t* req, int len) { return mesh_api::send_control(req, len); }

uint32_t random32() {
  uint32_t x;
  MeshApiBridge::mesh().getRNG()->random((uint8_t*)&x, sizeof x);
  return x;
}

gps::Fix fix() { return gps::fix(); }
void poll() {}
}  // namespace wd_mesh
