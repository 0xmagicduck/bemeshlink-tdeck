// Portable view of the MeshCore node for the UI. Apps include this, never MeshCore headers,
// so they also build in the desktop simulator (sim/). Device side: mesh_api_device.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace mesh_api {

enum ContactType : uint8_t { TYPE_NONE = 0, TYPE_CHAT = 1, TYPE_REPEATER = 2, TYPE_ROOM = 3, TYPE_SENSOR = 4 };

struct Contact {
  uint8_t pub_key[32];
  char name[32];
  uint8_t type;           // ContactType
  bool favourite;
  int8_t path_len;        // hops on the known direct path, -1 = unknown (flood)
  uint32_t last_advert;   // epoch seconds, their clock
  uint32_t last_heard;    // epoch seconds, our clock
  int32_t lat_e6, lon_e6; // 0,0 = no position
};

struct Channel {
  uint8_t idx;
  char name[32];
};

struct RadioStats {
  float freq_mhz, bw_khz;
  uint8_t sf, cr;
  int8_t tx_power_dbm;
  float last_rssi, last_snr;
  uint32_t packets_rx, packets_tx, rx_errors;
};

struct SelfInfo {
  char name[32];
  uint8_t pub_key[32];
  double lat, lon;        // advertised position, 0,0 = none
  uint32_t ble_pin;
  bool ble_connected;     // a phone app is attached over BLE
};

enum EventType : uint8_t {
  EV_DIRECT_MSG,      // text from a contact: contact, text, ts
  EV_CHANNEL_MSG,     // text on a channel: channel_idx, text ("sender: body"), ts
  EV_ACK,             // delivery ack: ack
  EV_CONTACT,         // advert heard / contact discovered: contact, is_new, hops
  EV_RX_RAW,          // every frame received: raw, raw_len, snr, rssi
  EV_CONTROL,         // control packet (e.g. node discovery reply): raw, raw_len, snr
  EV_CLI_REPLY,       // a repeater / room answered a CLI command: contact, text
};

struct Event {
  EventType type;
  const Contact* contact;
  uint8_t channel_idx;
  const char* text;
  uint32_t ts;          // sender timestamp
  uint32_t ack;
  bool is_new;
  uint8_t hops;         // path length the packet travelled (flood), 0xFF unknown
  float snr, rssi;
  const uint8_t* raw;   // EV_RX_RAW: full on-air frame; EV_CONTROL: payload
  int raw_len;
  const uint8_t* author;  // EV_DIRECT_MSG from a room server: first 4 key bytes of who posted, else null
};

typedef void (*Listener)(const Event& ev, void* ctx);
// Up to 12 listeners; called on the UI task, keep them short.
void subscribe(Listener fn, void* ctx);

// --- node ---
SelfInfo self();
void set_name(const char* name);
void set_position(double lat, double lon);   // advertised position
void send_advert(bool flood);                // flood = reach the whole mesh, else zero-hop
RadioStats radio();
// freq MHz, bw kHz, sf 7-12, cr 5-8, tx dBm; persisted, applied at once.
void set_radio(float freq, float bw, uint8_t sf, uint8_t cr, int8_t tx_dbm);
uint32_t now();                              // epoch seconds (mesh RTC)

// --- contacts ---
int contact_count();
bool contact_at(int i, Contact& out);
bool contact_find(const uint8_t* key_prefix, int prefix_len, Contact& out);
bool contact_remove(const uint8_t pub_key[32]);
// Adds by hand (a link, a node discovered while auto-add is off): pub_key, name, type, position and
// last_advert are used. False when the node is full. EV_CONTACT alone does not mean it was stored.
bool contact_add(const Contact& c);
int contact_max();
// Hops of the known direct path: fills out with hops * hash_bytes bytes; returns hops, -1 if unknown.
int contact_path(const uint8_t pub_key[32], uint8_t* out, int cap, int& hash_bytes);
bool contact_set_favourite(const uint8_t pub_key[32], bool fav);
bool contact_reset_path(const uint8_t pub_key[32]);

// --- channels ---
int channel_count();                         // configured channels
bool channel_at(int i, Channel& out);        // i-th configured channel; out.idx = its slot
// Joins "#name" (key = first 16 bytes of sha256("#name")) or "name" with a base64 PSK.
bool channel_add(const char* name, const char* psk_base64 /* nullptr for #hashtag */);
bool channel_remove(uint8_t idx);

// --- sending ---
// Direct text; fills ack (expected ack code) and timeout_ms. Returns false if not sent.
bool send_direct(const uint8_t pub_key[32], const char* text, uint8_t attempt, uint32_t& ack, uint32_t& timeout_ms);
bool send_channel(uint8_t channel_idx, const char* text);
// Zero-hop CONTROL packet (data[0] must have bit 7 set), e.g. a node discovery request;
// repeaters answer with EV_CONTROL events.
bool send_control(const uint8_t* data, int len);
// Ask a repeater or room server for its status; the reply comes back through fn.
typedef void (*StatusFn)(bool ok, const uint8_t* data, int len, void* ctx);
bool request_status(const uint8_t pub_key[32], StatusFn fn, void* ctx);
// Telemetry (CayenneLPP payload). discover_path floods the same request, so the answer also teaches
// the node the path to that contact (contact_path once fn runs).
bool request_telemetry(const uint8_t pub_key[32], StatusFn fn, void* ctx);
bool discover_path(const uint8_t pub_key[32], StatusFn fn, void* ctx);

void loop();   // device: drains deferred work; called by main loop
}  // namespace mesh_api
