// Réseau data model: what the app keeps from bemeshlink.app, parsers for each endpoint and the
// French formatting helpers. Plain C++ (no LVGL, no Arduino) so tests/test_network_*.cpp cover it.
// The structs are plain data: they are cached on SPIFFS as raw bytes (see network.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace netdata {

enum Level : uint8_t { LEVEL_UNKNOWN, LEVEL_OK, LEVEL_WARN, LEVEL_BAD };
enum Severity : uint8_t { SEV_INFO, SEV_WARNING, SEV_CRITICAL };
enum Status : uint8_t { ST_UNKNOWN, ST_UP, ST_UNCERTAIN, ST_LIKELY_DOWN, ST_DOWN, ST_IDLE, ST_RETIRED };

constexpr int SPARK = 48, MAX_PROBLEMS = 6, MAX_SEEN = 8;

struct Problem {
  uint8_t severity;
  uint32_t key;          // kind + first node: a new key is a new alert
  char title[112];
  char action[272];
};

// /summary + /score + /traffic + /observers
struct Overview {
  uint32_t fetched;      // mesh epoch of the last good fetch, 0 = never
  uint8_t level;
  int16_t up, in_service, down, observers;
  float score, score_24h;                  // national, now and about 24 h ago (NAN if unknown)
  float spark[SPARK]; uint8_t nspark;      // national score, oldest first
  char area[8];                            // area code the area_* fields belong to ("" = none)
  float area_score, area_24h;
  float area_spark[SPARK]; uint8_t narea;
  float pkts_h;                            // region packets in the last complete hour
  float pkts[24]; uint8_t npkts;
  uint8_t nproblems;
  Problem problems[MAX_PROBLEMS];
  uint32_t acked[MAX_SEEN];                // critical alerts the user has seen in the app
  uint32_t notified[MAX_SEEN];             // critical alerts already announced with a toast
};

// /nodes?region=true pages, reduced to the repeaters nearest a point
struct Repeater {
  char pk[65];
  char name[33];
  char area[8];
  uint8_t status;
  uint8_t observers;
  float lat, lon, km;
  float last_advert_h;
};
constexpr int NEAR_MAX = 20;
struct Nearby {
  uint32_t fetched;
  float lat, lon;        // where the list was computed
  uint8_t n;
  Repeater r[NEAR_MAX];  // nearest first
};

// /heard?node=<my key>: receptions of my adverts over 7 days
struct HeardBy {
  char name[33];
  uint32_t id;           // hash of the observer key
  uint16_t count;
  uint8_t min_hops;
  float best_snr;        // NAN if none reported
  uint32_t last;
};
struct Relay { char prefix[9]; uint16_t count; };
constexpr int HEARD_OBS = 10, HEARD_RELAYS = 6;
struct Heard {
  uint32_t fetched;
  uint32_t last;         // newest reception (server epoch), 0 = not heard
  uint16_t receptions, adverts;
  uint8_t observers;     // distinct observers (obs[] keeps the first HEARD_OBS)
  uint8_t nobs, nrelays;
  HeardBy obs[HEARD_OBS];   // most receptions first
  Relay relays[HEARD_RELAYS];
};

// /reach?lat&lon
struct ReachBest { char name[33]; char pk[9]; float p, km; char dir[4]; };
struct Reach {
  uint32_t fetched;
  float lat, lon;
  int16_t status;        // HTTP status of the answer: 200, 400 = outside the computed zone, 404...
  float street, window, roof;
  char advice[8];
  uint8_t nbest;
  ReachBest best[3];
};

// ---- parsers: false when the body is not what the endpoint should return ----
bool parse_summary(const char* body, size_t n, Overview& o);
// area: code whose history to extract ("" for none)
bool parse_score(const char* body, size_t n, const char* area, Overview& o);
bool parse_traffic(const char* body, size_t n, Overview& o);
long parse_total(const char* body, size_t n);   // data.total of a paged section, -1 on error
// Merges a page into the nearest list around (lat, lon). Returns next_offset, -1 when done, -2 on error.
long parse_nodes_page(const char* body, size_t n, float lat, float lon, Nearby& out);
bool parse_heard(const char* body, size_t n, Heard& h);
bool parse_reach(const char* body, size_t n, Reach& r);

// ---- alerts ----
int critical_unacked(const Overview& o);
void ack_all(Overview& o);
// Index of the first critical problem not yet announced (and marks every critical one announced), -1 if none.
int take_new_critical(Overview& o);

// ---- geometry ----
float distance_km(float lat1, float lon1, float lat2, float lon2);
const char* bearing_fr(float lat1, float lon1, float lat2, float lon2);   // "N", "NE", ..., "NO"
const char* dir_fr(const char* en);                                        // "NW" -> "NO"
// Area of the nearest repeater within 20 km that has one, "" otherwise.
const char* home_area(const Nearby& nb);
const char* area_name(const char* code);                                   // "be-bru" -> "Bruxelles"

// ---- French formatting ----
void fmt_ago(char* out, size_t n, long seconds);      // "à l’instant", "il y a 4 min", "il y a 3 h", "il y a 2 j"
void fmt_km(char* out, size_t n, float km);           // "850 m", "2,4 km", "12 km"
void fmt_dec(char* out, size_t n, float v, int decimals);   // "8,2"
void fmt_int(char* out, size_t n, long v);                  // "10 771"
const char* status_fr(uint8_t st);
const char* level_fr(uint8_t level);
// Keeps text the fonts can draw: drops emoji, flags and symbols beyond Latin, trims spaces.
void clean_name(char* s);
}  // namespace netdata
