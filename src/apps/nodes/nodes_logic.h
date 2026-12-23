// Pure logic of the Nodes app: formatting, geometry, list selection, MeshCore wire formats.
// No LVGL, no Arduino: tested on the host (tests/test_nodes_logic.cpp).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "core/mesh_api.h"

namespace nodes {

// ---- formatting (French) ----
// "à l'instant", "il y a 5 min", "il y a 3 h", "hier", "il y a 4 j", "il y a 2 mois"; "" when unknown.
void fmt_ago(uint32_t now, uint32_t t, char* out, size_t n);
// "45 s", "12 min", "5 h 12 min", "3 j 4 h".
void fmt_duration(uint32_t secs, char* out, size_t n);
// "850 m", "1,2 km", "12 km".
void fmt_distance(double meters, char* out, size_t n);
// "Direct", "1 saut", "3 sauts", "Diffusion" (path unknown).
const char* path_label(int8_t path_len, char* buf, size_t n);
// Up to two initials from the name, UTF-8 aware, upper-cased for ASCII: "Marie (Ixelles)" -> "MI".
void initials(const char* name, char* out, size_t n);
// First 8 key bytes as "a3f2 91c0 7b11 e4d2".
void fingerprint(const uint8_t key[32], char* out, size_t n);
void to_hex(const uint8_t* b, int len, char* out);           // out holds 2*len+1
bool from_hex(const char* s, uint8_t* out, int len);          // exactly 2*len hex chars
const char* type_label(uint8_t type);                         // "Contact", "Répéteur", ...

// ---- geometry ----
double distance_m(double lat1, double lon1, double lat2, double lon2);
double bearing_deg(double lat1, double lon1, double lat2, double lon2);   // 0 = north, clockwise
const char* cardinal(double deg);        // "N", "NE", "E", "SE", "S", "SO", "O", "NO"
const char* cardinal_long(double deg);   // "nord", "nord-est", ...
inline bool has_pos(const mesh_api::Contact& c) { return c.lat_e6 != 0 || c.lon_e6 != 0; }

// ---- list selection ----
enum Filter : uint8_t { F_ALL, F_FAV, F_REPEATER, F_ROOM, F_SENSOR, F_COUNT };
enum Sort : uint8_t { S_RECENT, S_DISTANCE, S_NAME, S_COUNT };
struct Origin { bool valid; double lat, lon; };
// Case- and accent-insensitive substring match on the name, or a hex prefix of the key.
bool matches(const mesh_api::Contact& c, const char* query);
// Writes the indices of the contacts to show into out (capacity n); returns how many.
// A non-empty query searches every contact and ignores the filter.
int select(const mesh_api::Contact* all, int n, Filter f, const char* query, Sort s,
           const Origin& me, uint16_t* out);

// ---- MeshCore contact URI (docs.meshcore.io/qr_codes) ----
// meshcore://contact/add?name=<urlenc>&public_key=<64 hex>&type=<1..4>; returns length or -1.
int contact_uri(const char* name, const uint8_t key[32], uint8_t type, char* out, size_t n);

// ---- repeater / room server status (RepeaterStats / ServerStats in MeshCore examples) ----
struct RemoteStatus {
  uint16_t batt_mv, tx_queue;
  int16_t noise_floor, last_rssi;
  uint32_t n_recv, n_sent, air_secs, uptime_secs;
  uint32_t sent_flood, sent_direct, recv_flood, recv_direct;
  uint16_t err_events;
  float last_snr;
  uint16_t direct_dups, flood_dups;
  bool repeater_ext;          // the two fields below are present (repeater, 56 bytes)
  uint32_t rx_air_secs, recv_errors;
  bool room_ext;              // the two fields below are present (room server, 52 bytes)
  uint16_t posted, post_push;
};
// data = reply after the 4-byte tag. False when shorter than the common 48-byte part.
bool parse_status(const uint8_t* data, int len, RemoteStatus& out);

// ---- telemetry (CayenneLPP, as MeshCore answers REQ_TYPE_GET_TELEMETRY_DATA) ----
struct Reading {
  uint8_t channel, type;
  float v[3];               // GPS: latitude, longitude, altitude (m); else v[0]
};
constexpr uint8_t LPP_GPS_TYPE = 136;
// data = reply after the 4-byte tag (zero padded). Stops at the padding, a truncated value or an
// unknown type; returns how many readings were decoded.
int parse_lpp(const uint8_t* data, int len, Reading* out, int cap);
// French label ("Batterie", "Température"…) and formatted value ("4,02 V") of a reading.
void format_reading(const Reading& r, char* label, size_t ln, char* value, size_t vn);

// ---- trace (PAYLOAD_TYPE_TRACE) ----
constexpr int TRACE_MAX = 64;
// Trace hash size code for a contact path: hash bytes 1 -> 0, 2 or 3 -> 1 (2 bytes).
int trace_size_code(int path_hash_bytes);
// Builds out -> [dest] -> back from the contact's out_path (hops entries of hash_bytes each).
// include_dest: the destination forwards traces (repeaters); otherwise the last repeater turns it. Returns bytes written, 0 if nothing
// to trace, -1 if too long. Entries are 1 << size_code bytes.
int trace_path(const uint8_t* out_path, int hops, int hash_bytes, const uint8_t dest_key[32],
               bool include_dest, uint8_t* out, int cap);
struct TraceResult {
  int hops;                    // hash entries in the path
  int hash_bytes;
  uint8_t hashes[TRACE_MAX * 2];
  float snr[TRACE_MAX + 1];    // snr[i] = link into hop i; snr[hops] = last hop back to us
};
// Parses a raw on-air frame; true when it is our completed trace (tag match, every hop answered).
bool parse_trace(const uint8_t* raw, int len, uint32_t tag, float final_snr, TraceResult& out);

}  // namespace nodes
