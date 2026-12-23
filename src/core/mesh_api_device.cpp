// mesh_api on the real node: mirrors what MyMesh does for companion commands, minus the frames.
#include <Arduino.h>
#include <SHA256.h>
// base64.hpp defines its functions non-inline and MeshCore already includes it once.
unsigned int decode_base64(const unsigned char input[], unsigned int input_length, unsigned char output[]);
#include "mesh_api.h"
#include "mesh_bridge.h"

namespace mesh_api {

struct Sub { Listener fn; void* ctx; };
static Sub g_subs[12];

void subscribe(Listener fn, void* ctx) {
  for (auto& s : g_subs) if (!s.fn) { s = {fn, ctx}; return; }
}
static void emit(const Event& ev) {
  for (auto& s : g_subs) if (s.fn) s.fn(ev, s.ctx);
}

static void to_contact(const ContactInfo& c, Contact& o) {
  memcpy(o.pub_key, c.id.pub_key, 32);
  strncpy(o.name, c.name, sizeof o.name);
  o.name[sizeof o.name - 1] = 0;
  o.type = c.type;
  o.favourite = c.isFav();
  o.path_len = c.out_path_len == OUT_PATH_UNKNOWN ? -1 : (c.out_path_len & 63);
  o.last_advert = c.last_advert_timestamp;
  o.last_heard = c.lastmod;
  o.lat_e6 = c.gps_lat;
  o.lon_e6 = c.gps_lon;
}

static uint8_t hops_of(const mesh::Packet* p) {
  return p && p->isRouteFlood() ? p->getPathHashCount() : 0xFF;
}

class UiListener : public MeshEventListener {
 public:
  void onMessageRecv(mesh::Packet* pkt, const ContactInfo& from, uint8_t txt_type, uint32_t ts, const char* text) override {
    if (txt_type == TXT_TYPE_CLI_COMMAND) return;
    Contact c;
    to_contact(from, c);
    Event ev{};
    ev.type = EV_DIRECT_MSG; ev.contact = &c; ev.text = text; ev.ts = ts; ev.hops = hops_of(pkt);
    ev.snr = pkt ? pkt->getSNR() : 0;
    if (txt_type == TXT_TYPE_CLI_DATA) ev.type = EV_CLI_REPLY;
    else if (txt_type == TXT_TYPE_SIGNED_PLAIN) ev.author = mesh_signed_author;
    emit(ev);
  }
  void onChannelMessageRecv(mesh::Packet* pkt, ChannelDetails& ch, const char* text) override {
    Event ev{};
    ev.type = EV_CHANNEL_MSG; ev.text = text; ev.hops = hops_of(pkt);
    ev.snr = pkt ? pkt->getSNR() : 0;
    ev.channel_idx = (uint8_t)MeshApiBridge::mesh().findChannelIdx(ch.channel);
    ev.ts = MeshApiBridge::mesh().getRTCClock()->getCurrentTime();
    emit(ev);
  }
  void onQueueSizeChanged(int) override {}
  void onDiscoveredContact(ContactInfo& contact, bool is_new, uint8_t path_len, const uint8_t*) override {
    Contact c;
    to_contact(contact, c);
    Event ev{};
    ev.type = EV_CONTACT; ev.contact = &c; ev.is_new = is_new; ev.hops = path_len & 63;
    emit(ev);
  }
  void onControlDataRecv(const mesh::Packet* pkt) override {
    Event ev{};
    ev.type = EV_CONTROL; ev.raw = pkt->payload; ev.raw_len = pkt->payload_len; ev.snr = pkt->getSNR();
    emit(ev);
  }
  void onACKRecv(uint32_t ack) override {
    Event ev{};
    ev.type = EV_ACK; ev.ack = ack;
    emit(ev);
  }
};
static UiListener g_listener;

// Pending requests from the UI. The reply reflects the tag, so a reply to a phone-app request to the
// same node is left to the phone.
struct PendingStatus { uint8_t key[4]; uint32_t tag; StatusFn fn; void* ctx; uint32_t until; };
static PendingStatus g_status[4];

static bool on_response(const ContactInfo& contact, const uint8_t* data, uint8_t len) {
  for (auto& p : g_status) {
    // the reply starts with our request's tag: a late answer to an earlier request is not this one's
    if (p.fn && len >= 4 && memcmp(p.key, contact.id.pub_key, 4) == 0 && memcmp(data, &p.tag, 4) == 0) {
      StatusFn fn = p.fn;
      p.fn = nullptr;
      fn(true, data + 4, len - 4, p.ctx);
      return true;
    }
  }
  return false;
}

static void on_rx(float snr, float rssi, const uint8_t raw[], int len) {
  Event ev{};
  ev.type = EV_RX_RAW; ev.raw = raw; ev.raw_len = len; ev.snr = snr; ev.rssi = rssi;
  emit(ev);
}

void attach() {   // called once from main after the_mesh.begin()
  MeshApiBridge::mesh().setListener(&g_listener);
  mesh_rx_tap = on_rx;
  mesh_response_tap = on_response;
}

void loop() {
  uint32_t now = millis();
  for (auto& p : g_status) {
    if (p.fn && (int32_t)(now - p.until) > 0) {
      StatusFn fn = p.fn;
      p.fn = nullptr;
      fn(false, nullptr, 0, p.ctx);
    }
  }
}

SelfInfo self() {
  SelfInfo s{};
  NodePrefs& pr = MeshApiBridge::prefs();
  strncpy(s.name, pr.node_name, sizeof s.name - 1);
  memcpy(s.pub_key, MeshApiBridge::mesh().self_id.pub_key, 32);
  s.lat = sensors.node_lat;
  s.lon = sensors.node_lon;
  s.ble_pin = MeshApiBridge::mesh().getBLEPin();
  s.ble_connected = MeshApiBridge::phone_connected();
  return s;
}

void set_name(const char* name) {
  NodePrefs& pr = MeshApiBridge::prefs();
  strncpy(pr.node_name, name, sizeof pr.node_name - 1);
  pr.node_name[sizeof pr.node_name - 1] = 0;
  MeshApiBridge::save_prefs();
}

void set_position(double lat, double lon) {
  sensors.node_lat = lat;
  sensors.node_lon = lon;
  MeshApiBridge::save_prefs();
}

void send_advert(bool flood) {
  MyMesh& m = MeshApiBridge::mesh();
  NodePrefs& pr = MeshApiBridge::prefs();
  mesh::Packet* pkt = pr.advert_loc_policy == ADVERT_LOC_NONE
      ? m.createSelfAdvert(pr.node_name)
      : m.createSelfAdvert(pr.node_name, sensors.node_lat, sensors.node_lon);
  if (!pkt) return;
  if (flood) MeshApiBridge::send_flood_scoped(pkt);
  else m.sendZeroHop(pkt);
}

RadioStats radio() {
  NodePrefs& pr = MeshApiBridge::prefs();
  RadioStats r{};
  r.freq_mhz = pr.freq; r.bw_khz = pr.bw; r.sf = pr.sf; r.cr = pr.cr; r.tx_power_dbm = pr.tx_power_dbm;
  r.last_rssi = radio_driver.getLastRSSI();
  r.last_snr = radio_driver.getLastSNR();
  r.packets_rx = radio_driver.getPacketsRecv();
  r.packets_tx = radio_driver.getPacketsSent();
  r.rx_errors = radio_driver.getPacketsRecvErrors();
  return r;
}

void set_radio(float freq, float bw, uint8_t sf, uint8_t cr, int8_t tx) {
  if (freq < 150 || freq > 2500 || sf < 5 || sf > 12 || cr < 5 || cr > 8 || bw < 7 || bw > 500) return;
  if (tx < -9 || tx > LORA_TX_POWER) return;
  NodePrefs& pr = MeshApiBridge::prefs();
  pr.freq = freq; pr.bw = bw; pr.sf = sf; pr.cr = cr; pr.tx_power_dbm = tx;
  MeshApiBridge::save_prefs();
  radio_driver.setParams(pr.freq, pr.bw, pr.sf, pr.cr);
  radio_driver.setTxPower(pr.tx_power_dbm);
}

uint32_t now() { return MeshApiBridge::mesh().getRTCClock()->getCurrentTime(); }

int contact_count() { return MeshApiBridge::mesh().getNumContacts(); }

bool contact_at(int i, Contact& out) {
  ContactInfo c;
  if (!MeshApiBridge::mesh().getContactByIdx(i + MAX_ANON_CONTACTS, c)) return false;
  to_contact(c, out);
  return true;
}

bool contact_find(const uint8_t* prefix, int n, Contact& out) {
  ContactInfo* c = MeshApiBridge::mesh().lookupContactByPubKey(prefix, n);
  if (!c) return false;
  to_contact(*c, out);
  return true;
}

bool contact_remove(const uint8_t key[32]) {
  ContactInfo* c = MeshApiBridge::mesh().lookupContactByPubKey(key, 32);
  if (!c || !MeshApiBridge::mesh().removeContact(*c)) return false;
  MeshApiBridge::delete_blob(key, 32);
  MeshApiBridge::contacts_dirty();
  return true;
}

bool contact_set_favourite(const uint8_t key[32], bool fav) {
  ContactInfo* c = MeshApiBridge::mesh().lookupContactByPubKey(key, 32);
  if (!c) return false;
  c->flags = fav ? (c->flags | 0x01) : (c->flags & ~0x01);
  MeshApiBridge::contacts_dirty();
  return true;
}

bool contact_reset_path(const uint8_t key[32]) {
  ContactInfo* c = MeshApiBridge::mesh().lookupContactByPubKey(key, 32);
  if (!c) return false;
  c->out_path_len = OUT_PATH_UNKNOWN;
  MeshApiBridge::contacts_dirty();
  return true;
}

static bool slot_used(const ChannelDetails& ch) {
  for (uint8_t b : ch.channel.secret) if (b) return true;
  return false;
}

int channel_count() {
  int n = 0;
  ChannelDetails ch;
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++)
    if (MeshApiBridge::mesh().getChannel(i, ch) && slot_used(ch)) n++;
  return n;
}

bool channel_at(int k, Channel& out) {
  ChannelDetails ch;
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    if (!MeshApiBridge::mesh().getChannel(i, ch) || !slot_used(ch)) continue;
    if (k-- == 0) {
      out.idx = i;
      strncpy(out.name, ch.name, sizeof out.name - 1);
      out.name[sizeof out.name - 1] = 0;
      return true;
    }
  }
  return false;
}

bool channel_add(const char* name, const char* psk_base64) {
  MyMesh& m = MeshApiBridge::mesh();
  int slot = -1;
  ChannelDetails ch;
  for (int i = 0; i < MAX_GROUP_CHANNELS && slot < 0; i++)
    if (m.getChannel(i, ch) && !slot_used(ch)) slot = i;
  if (slot < 0) return false;
  memset(&ch, 0, sizeof ch);
  strncpy(ch.name, name, sizeof ch.name - 1);
  if (!psk_base64) {   // #hashtag channel: key = sha256(name)[0..15]
    uint8_t h[32];
    SHA256 sha;
    sha.update(name, strlen(name));
    sha.finalize(h, sizeof h);
    memcpy(ch.channel.secret, h, 16);
  } else {
    int len = decode_base64((unsigned char*)psk_base64, strlen(psk_base64), ch.channel.secret);
    if (len != 16 && len != 32) return false;
  }
  if (!m.setChannel(slot, ch)) return false;
  MeshApiBridge::save_channels();
  return true;
}

bool channel_remove(uint8_t idx) {
  ChannelDetails ch;
  memset(&ch, 0, sizeof ch);
  if (!MeshApiBridge::mesh().setChannel(idx, ch)) return false;
  MeshApiBridge::save_channels();
  return true;
}

bool send_direct(const uint8_t key[32], const char* text, uint8_t attempt, uint32_t& ack, uint32_t& timeout_ms) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  if (!c) return false;
  uint32_t ts = m.getRTCClock()->getCurrentTimeUnique();
  int r = m.sendMessage(*c, ts, attempt, text, ack, timeout_ms);
  if (r == MSG_SEND_FAILED) return false;
  MeshApiBridge::expect_ack(ack, c);   // lets MyMesh learn the path from the ack
  return true;
}

bool send_channel(uint8_t idx, const char* text) {
  MyMesh& m = MeshApiBridge::mesh();
  ChannelDetails ch;
  if (!m.getChannel(idx, ch) || !slot_used(ch)) return false;
  return m.sendGroupMessage(m.getRTCClock()->getCurrentTimeUnique(), ch.channel,
                            MeshApiBridge::prefs().node_name, text, strlen(text));
}

bool send_control(const uint8_t* data, int len) {
  if (len < 1 || !(data[0] & 0x80)) return false;
  mesh::Packet* p = MeshApiBridge::mesh().createControlData(data, len);
  if (!p) return false;
  MeshApiBridge::mesh().sendZeroHop(p);
  return true;
}

static bool request(const uint8_t key[32], uint8_t req_type, bool flood, StatusFn fn, void* ctx) {
  MyMesh& m = MeshApiBridge::mesh();
  ContactInfo* c = m.lookupContactByPubKey(key, 32);
  if (!c) return false;
  PendingStatus* slot = nullptr;
  for (auto& p : g_status) if (!p.fn) { slot = &p; break; }
  if (!slot) return false;
  uint32_t tag, est;
  uint8_t saved = c->out_path_len;
  if (flood) c->out_path_len = OUT_PATH_UNKNOWN;   // as CMD_SEND_PATH_DISCOVERY_REQ does
  int r = m.sendRequest(*c, req_type, tag, est);
  c->out_path_len = saved;
  if (r == MSG_SEND_FAILED) return false;
  memcpy(slot->key, key, 4);
  slot->tag = tag; slot->fn = fn; slot->ctx = ctx;
  slot->until = millis() + est + 5000;
  return true;
}
bool request_status(const uint8_t key[32], StatusFn fn, void* ctx) { return request(key, REQ_TYPE_GET_STATUS, false, fn, ctx); }
bool request_telemetry(const uint8_t key[32], StatusFn fn, void* ctx) { return request(key, REQ_TYPE_GET_TELEMETRY_DATA, false, fn, ctx); }
bool discover_path(const uint8_t key[32], StatusFn fn, void* ctx) { return request(key, REQ_TYPE_GET_TELEMETRY_DATA, true, fn, ctx); }

int contact_max() { return MAX_CONTACTS; }

bool contact_add(const Contact& in) {
  MyMesh& m = MeshApiBridge::mesh();
  if (m.lookupContactByPubKey(in.pub_key, 32)) return true;
  ContactInfo c{};
  memcpy(c.id.pub_key, in.pub_key, 32);
  strncpy(c.name, in.name, sizeof c.name - 1);
  c.type = in.type;
  c.out_path_len = OUT_PATH_UNKNOWN;
  c.last_advert_timestamp = in.last_advert;   // 0 = the next advert is never taken for a replay
  c.lastmod = m.getRTCClock()->getCurrentTime();
  c.gps_lat = in.lat_e6;
  c.gps_lon = in.lon_e6;
  if (!m.addContact(c)) return false;
  MeshApiBridge::contacts_dirty();
  return true;
}

int contact_path(const uint8_t key[32], uint8_t* out, int cap, int& hash_bytes) {
  ContactInfo* c = MeshApiBridge::mesh().lookupContactByPubKey(key, 32);
  if (!c || c->out_path_len == OUT_PATH_UNKNOWN) return -1;
  int hops = c->out_path_len & 63;
  hash_bytes = (c->out_path_len >> 6) + 1;
  if (hops * hash_bytes > cap || hops * hash_bytes > MAX_PATH_SIZE) return -1;
  memcpy(out, c->out_path, hops * hash_bytes);
  return hops;
}
}  // namespace mesh_api
