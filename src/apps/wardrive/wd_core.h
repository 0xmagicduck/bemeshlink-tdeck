// Wardrive logic with no LVGL, Arduino or MeshCore: packet parsing, the MeshMapper item encoder,
// the ping scheduler and the odometer. Host-tested (tests/test_wardrive_*.cpp).
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace wd {

// ---- geometry ----
double metres(double lat1, double lon1, double lat2, double lon2);   // equirectangular, < 0.1 % off at 10 km

// ---- on-air frames ----
// header: route (bits 0-1), payload type (bits 2-5); routes 0 and 3 carry 4 bytes of transport codes;
// path_len byte: hash size - 1 (bits 6-7) | hop count (bits 0-5). TRACE (type 9) paths are SNR bytes.
enum : uint8_t { ROUTE_TFLOOD = 0, ROUTE_FLOOD = 1, ROUTE_DIRECT = 2, ROUTE_TDIRECT = 3 };
enum : uint8_t { PT_ADVERT = 4, PT_GRP_TXT = 5, PT_TRACE = 9 };
struct Pkt {
  uint8_t route, type, hops, hash_size;
  const uint8_t* path;
  const uint8_t* payload;
  int payload_len;
};
bool parse_packet(const uint8_t* raw, int len, Pkt& out);
// Hex id of path entry k ("4e", or "4e1a" with 2-byte hashes). out >= 9 chars.
void hop_hex(const Pkt& p, int k, char* out);
// The repeater a passively heard frame came from directly (last hop of a flood, or a repeater's own
// zero-hop advert: first 4 key bytes). false when the frame says nothing about one.
bool direct_hop(const Pkt& p, char* out);

// ---- node discovery (MeshCore CTL_TYPE_NODE_DISCOVER_*) ----
constexpr int DISC_REQ_LEN = 10;
void disc_request(uint32_t tag, uint8_t out[DISC_REQ_LEN]);   // repeaters only, full keys
struct DiscAnswer { uint32_t tag; float remote_snr; uint8_t pub_key[32]; };
bool parse_disc_answer(const uint8_t* payload, int len, DiscAnswer& out);

// ---- what one ping heard ----
constexpr int MAX_HEARD = 8;
struct Heard {
  char id[9];        // hop id ("4e") for echoes, first key byte for discovery answers
  bool has_snr;      // echo: only when that repeater was heard directly
  float snr;         // dB, as heard here
  bool disc;         // a discovery answer (full key known)
  uint8_t key[32];   // disc only
  float remote_snr;  // disc only: how the repeater heard us
  int16_t rssi;      // disc only, 0 = unknown
};
// Hop ids come in 1, 2 or 3 bytes (our ping's path hash size; discovery answers give one): the same
// repeater when one is a prefix of the other, or starts the full key of a discovery answer.
bool same_id(const char* a, const char* b);
bool id_of_key(const char* id, const uint8_t* key, int key_len);
bool same_heard(const Heard& a, const Heard& b);
// Keeps the best direct SNR per id (an echo heard directly beats one relayed further).
void heard_add_echo(Heard* list, int& n, const char* id, bool direct, float snr);
// One answer per key; returns false if already known or full.
bool heard_add_disc(Heard* list, int& n, const DiscAnswer& a, float local_snr, int16_t rssi);

// ---- MeshMapper items (POST /api/v1/wardrive, {"data":[...]}, see README.md) ----
struct Origin {
  char contact[9];   // first 4 bytes of our public key, upper-case hex
  int8_t tx_dbm;
  float freq_mhz;
};
struct Where {
  uint32_t ts;
  double lat, lon;
  bool has_alt;
  float alt_m;       // GPS altitude above mean sea level
};
// MeshMapper's heard_repeats: "4E(12.25),77(null)", or "None". Echoes only.
int heard_text(const Heard* h, int n, char* out, int max);
// Each returns the JSON length written (no newline), or -1 if it did not fit.
int encode_tx(const Where& w, const Origin& o, const Heard* h, int n, char* out, int max);
int encode_rx(const Where& w, const Origin& o, const char* id, float snr, char* out, int max);
// answer == nullptr: a discovery nobody answered (repeater_id null).
int encode_disc(const Where& w, const Origin& o, const Heard* answer, char* out, int max);
// Newline-separated items -> {"data":[a,b,...]}. Returns length, or -1 if it did not fit.
int batch_body(const char* lines, int len, char* out, int max, int* items = nullptr);
// {"success":true,"accepted":3,"duplicates":1,...} -> accepted + duplicates; -1 if not a success.
int parse_upload_reply(const char* body);

// ---- scheduler ----
struct SchedConfig {
  uint16_t dist_m;        // automatic ping once this far from the last one
  uint16_t every_s;       // and at the latest this often while moving (0 = distance only)
  uint16_t min_gap_s;     // never closer than this (airtime: every repeater relays each ping)
  uint16_t privacy_m;     // 0 = off
  bool has_home;
  double home_lat, home_lon;
};
struct SchedState {
  bool pinged;            // a ping was sent this session
  double lat, lon;        // where
  uint32_t at_s;          // session clock, seconds
  uint32_t skipped_s;     // the last ping skipped as Covered (session clock): restarts the timed wait
};
// Covered: an automatic ping was due, but this session already pinged within dist_m / 2 of here.
enum class Decision : uint8_t { NoFix, Privacy, Cooldown, Move, Ping, Covered };
struct Verdict {
  Decision d;
  uint32_t wait_s;        // Cooldown: seconds left; Move with every_s: seconds until a timed ping
  uint32_t left_m;        // Move: metres left
};
constexpr uint16_t TIMED_MIN_MOVE_M = 30;   // a timed ping still needs this much movement (no pings while parked)

// Where this session pinged: a ring of positions (1e-6 degrees), the oldest forgotten first. near() is a
// linear scan in float, asked only when a ping is due (at most once per few dozen metres), so 2000
// points cost well under a millisecond without double maths on the ESP32.
struct Covered {
  int32_t (*pts)[2] = nullptr;
  int cap = 0, n = 0, head = 0;
  ~Covered();
  bool init(int capacity);   // heap (PSRAM on the device)
  void clear() { n = head = 0; }
  void add(double lat, double lon);
  bool near(double lat, double lon, double r_m) const;
};
// cov: when given, an automatic ping due where cov is near (dist_m / 2) becomes Decision::Covered.
Verdict decide(const SchedConfig& c, const SchedState& s, bool fix_ok, double lat, double lon, uint32_t now_s,
               const Covered* cov = nullptr);
bool in_privacy_zone(const SchedConfig& c, double lat, double lon);

// ---- odometer: ignores GPS jitter by only counting steps of STEP_M or more ----
struct Odometer {
  static constexpr double STEP_M = 15;
  static constexpr uint32_t MOVING_MS = 20000;   // a 15 m step at walking pace takes ~13 s
  bool has = false, stepped = false;
  double lat = 0, lon = 0, total_m = 0;
  uint32_t step_ms = 0;
  void feed(double la, double lo, uint32_t now_ms);
  // Moved for real lately: the GPS speed alone reads a few km/h of jitter on a parked device.
  bool moving(uint32_t now_ms) const { return stepped && now_ms - step_ms < MOVING_MS; }
};

// Upload retry delay after `failures` consecutive failures: 15 s doubling up to 10 min.
uint32_t backoff_s(int failures);
}  // namespace wd
