// messages_mesh.h on the real node, through MeshApiBridge.
#include <Arduino.h>
#include <SHA256.h>
#include "messages_mesh.h"
#include "core/mesh_bridge.h"

namespace msgmesh {

// Sender timestamps of the last group texts we could decrypt, keyed by channel and text hash.
struct Seen { uint8_t idx; uint32_t text_hash, ts; };
static Seen g_seen[6];
static int g_seen_next;

static uint32_t fnv(const char* s) {
  uint32_t h = 2166136261u;
  for (; *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; }
  return h;
}

void begin() {}

// The repeater that heard us directly is the first path entry of a flood; a direct packet loses
// each hop as it goes, so there it is the first hop of the path we stored for the contact.
static void fill_relay(const mesh::Packet& pkt, const ContactInfo* c, Echo& out) {
  int sz = pkt.getPathHashSize(), left = pkt.getPathHashCount();
  if (pkt.isRouteFlood()) {
    out.hops = (uint8_t)left;
    if (left && sz <= 3) { memcpy(out.relay, pkt.path, sz); out.relay_len = (uint8_t)sz; }
  } else if (c && c->out_path_len != OUT_PATH_UNKNOWN) {
    int csz = (c->out_path_len >> 6) + 1, total = c->out_path_len & 63;
    out.hops = (uint8_t)(total - left);
    if (total && csz <= 3) { memcpy(out.relay, c->out_path, csz); out.relay_len = (uint8_t)csz; }
  }
  out.direct = out.hops == 1;
}

bool on_event(const mesh_api::Event& ev, Echo& out) {
  if (ev.type != mesh_api::EV_RX_RAW || ev.raw_len < 4) return false;
  mesh::Packet pkt;
  if (!pkt.readFrom(ev.raw, (uint8_t)ev.raw_len)) return false;
  MyMesh& m = MeshApiBridge::mesh();
  uint8_t data[MAX_PACKET_PAYLOAD + 1];
  out = Echo{};
  out.snr = ev.snr;
  if (pkt.getPayloadType() == PAYLOAD_TYPE_TXT_MSG) {   // ours: source hash is us
    if (pkt.payload_len < 2 + CIPHER_MAC_SIZE + CIPHER_BLOCK_SIZE || !m.self_id.isHashMatch(&pkt.payload[1])) return false;
    ContactsIterator it = m.startContactsIterator();
    ContactInfo copy;
    while (it.hasNext(&m, copy)) {
      if (copy.id.pub_key[0] != pkt.payload[0]) continue;
      ContactInfo* c = m.lookupContactByPubKey(copy.id.pub_key, PUB_KEY_SIZE);   // keeps its cached secret
      if (!c) continue;
      int len = mesh::Utils::MACThenDecrypt(c->getSharedSecret(m.self_id), data, &pkt.payload[2], pkt.payload_len - 2);
      if (len < 5) continue;
      out.dm = true;
      memcpy(out.key, c->id.pub_key, 32);
      memcpy(&out.ts, data, 4);
      fill_relay(pkt, c, out);
      return true;
    }
    return false;
  }
  if (pkt.getPayloadType() != PAYLOAD_TYPE_GRP_TXT) return false;
  if (pkt.payload_len < 1 + CIPHER_MAC_SIZE + CIPHER_BLOCK_SIZE) return false;
  ChannelDetails ch;
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    if (!m.getChannel(i, ch) || ch.channel.hash[0] != pkt.payload[0]) continue;
    int len = mesh::Utils::MACThenDecrypt(ch.channel.secret, data, &pkt.payload[1], pkt.payload_len - 1);
    if (len <= 5) continue;
    data[len] = 0;
    uint32_t ts;
    memcpy(&ts, data, 4);
    const char* text = (const char*)&data[5];
    const char* me = MeshApiBridge::prefs().node_name;
    size_t ml = strlen(me);
    if (!strncmp(text, me, ml) && text[ml] == ':' && pkt.isRouteFlood() && pkt.getPathHashCount()) {
      out.idx = (uint8_t)i;   // "<our name>: ..." relayed: the app matches the timestamp
      out.ts = ts;
      fill_relay(pkt, nullptr, out);
      return true;
    }
    Seen& s = g_seen[g_seen_next];
    g_seen_next = (g_seen_next + 1) % (int)(sizeof g_seen / sizeof g_seen[0]);
    s.idx = (uint8_t)i;
    s.ts = ts;
    s.text_hash = fnv(text);
    return false;
  }
  return false;
}

uint32_t channel_sender_ts(uint8_t idx, const char* text, uint32_t fallback) {
  uint32_t h = fnv(text);
  for (auto& s : g_seen) if (s.ts && s.idx == idx && s.text_hash == h) return s.ts;
  return fallback;
}

bool send_channel(uint8_t idx, const char* text, uint32_t ts, uint8_t scope_mode, const char* region) {
  MyMesh& m = MeshApiBridge::mesh();
  ChannelDetails ch;
  if (!m.getChannel(idx, ch)) return false;
  TransportKey& scope = MeshApiBridge::send_scope();
  bool& unscoped = MeshApiBridge::send_unscoped();
  TransportKey saved = scope;
  bool saved_unscoped = unscoped;
  memset(scope.key, 0, sizeof scope.key);   // null = node default scope
  unscoped = scope_mode == 1;
  if (scope_mode == 2 && region && *region) {   // same key as TransportKeyStore::getAutoKeyFor("#name")
    char name[32];
    snprintf(name, sizeof name, "#%s", region);
    uint8_t h[32];
    SHA256 sha;
    sha.update(name, strlen(name));
    sha.finalize(h, sizeof h);
    memcpy(scope.key, h, sizeof scope.key);
  }
  bool ok = m.sendGroupMessage(ts, ch.channel, MeshApiBridge::prefs().node_name, text, strlen(text));
  scope = saved;   // the phone app's override (CMD_SET_FLOOD_SCOPE_KEY) stays as it set it
  unscoped = saved_unscoped;
  return ok;
}

bool send_direct(const uint8_t key[32], const char* text, uint32_t ts, uint8_t attempt, bool flood,
                 uint32_t& ack, uint32_t& timeout_ms) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  if (!c) return false;
  if (flood && c->out_path_len != OUT_PATH_UNKNOWN) {
    c->out_path_len = OUT_PATH_UNKNOWN;   // what CMD_RESET_PATH does
    MeshApiBridge::contacts_dirty();
  }
  if (m.sendMessage(*c, ts, attempt, text, ack, timeout_ms) == MSG_SEND_FAILED) return false;
  MeshApiBridge::expect_ack(ack, c);   // lets MyMesh learn the return path from the ack
  return true;
}

int path_hash_bytes() { return MeshApiBridge::prefs().path_hash_mode + 1; }

void set_path_hash_bytes(int bytes) {
  if (bytes < 1 || bytes > 3) return;
  MeshApiBridge::prefs().path_hash_mode = (uint8_t)(bytes - 1);
  MeshApiBridge::save_prefs();
}

void default_scope(char* out, size_t cap) {
  snprintf(out, cap, "%s", MeshApiBridge::prefs().default_scope_name);
}

bool channel_secret(uint8_t idx, uint8_t out[32], int& len) {
  ChannelDetails ch;
  if (!MeshApiBridge::mesh().getChannel(idx, ch)) return false;
  memcpy(out, ch.channel.secret, 32);
  len = 16;
  for (int i = 16; i < 32; i++) if (out[i]) len = 32;
  for (int i = 0; i < len; i++) if (out[i]) return true;
  return false;
}

void random_bytes(uint8_t* out, int n) {
  for (int i = 0; i < n; i += 4) {
    uint32_t r = esp_random();
    for (int k = 0; k < 4 && i + k < n; k++) out[i + k] = (uint8_t)(r >> (8 * k));
  }
}

void node_name(char* out, size_t cap) { snprintf(out, cap, "%s", MeshApiBridge::prefs().node_name); }

void poll() {}
}  // namespace msgmesh
