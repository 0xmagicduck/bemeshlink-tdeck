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
  int16_t followed_up, followed;           // the counts bemeshlink.app shows (-1: an older server)
  uint32_t score_fetched;                  // mesh epoch of the /score the score_* fields come from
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
// Every repeater of the region by the first 4 bytes of its key: names for hop prefixes, Merle's
// [[refs]], neighbours and bottlenecks, which the server gives as keys only.
constexpr int DIR_MAX = 1024;
struct DirEntry { uint32_t id; char name[33]; char area[8]; };
struct Directory { uint16_t n; DirEntry e[DIR_MAX]; };
uint32_t key_id(const char* hex);   // first 8 hex digits, 0 if there are fewer
const DirEntry* dir_find(const Directory& d, uint32_t id);
// Merges a page into the nearest list around (lat, lon) and into dir (may be null). Returns next_offset,
// -1 when done, -2 on error.
long parse_nodes_page(const char* body, size_t n, float lat, float lon, Nearby& out, Directory* dir = nullptr);
bool parse_heard(const char* body, size_t n, Heard& h);
bool parse_reach(const char* body, size_t n, Reach& r);

// ---- one repeater: /nodes/{pk} and /history/{pk} ----
constexpr int NEIGH_MAX = 8, HOURS = 168;
struct Neighbour { uint32_t id; float km, snr_in; };
struct Card {
  char pk[65], name[33], area[8];
  uint8_t status, nneigh;
  float lat, lon;            // NAN unknown
  float relays_24h, up7, up30, last_advert_h, range50_km, duty_24h;
  char clock[8];             // server category: ok, drift, wrong, reset, unset ("" = not measured)
  float clock_offset_s;
  char hours[HOURS + 1];     // one letter per hour, oldest first: U Q L D I R or . ("" = no history)
  Neighbour neigh[NEIGH_MAX];   // strongest first
};
bool parse_node(const char* body, size_t n, Card& c);
bool parse_history(const char* body, size_t n, Card& c);
const char* clock_fr(const char* category);

// ---- watched repeaters ----
constexpr int WATCH_MAX = 8;
struct Watched { char pk[65]; char name[33]; uint8_t status, confirmed; uint32_t checked; };
struct Watch { uint8_t n; Watched w[WATCH_MAX]; };
int watch_find(const Watch& w, const char* pk);   // index, -1 when not watched
// Takes a new status. -1: went down, +1: came back, 0: nothing to say. Only up and (likely) down count:
// "uncertain" or "silent" keeps the last answer, so a flickering repeater does not ring twice.
int watch_update(Watched& w, uint8_t status);
inline bool is_down(uint8_t st) { return st == ST_DOWN || st == ST_LIKELY_DOWN; }

// ---- my province: /incidents?open=true&area= and /bottlenecks ----
constexpr int INC_MAX = 8, NECK_MAX = 5;
struct Incident { char pk[65], name[33]; uint8_t status; uint16_t n_cut; uint32_t start; };
struct Neck { uint32_t id; float value; };   // busy: duty over 24 h (0-1); single: repeaters it holds
struct Province {
  char area[8];
  uint8_t ninc, nbusy, nsingle;
  uint16_t total;           // open outages, listed or not
  float load;               // channel load 0-1, NAN unknown
  Incident inc[INC_MAX];
  Neck busy[NECK_MAX], single[NECK_MAX];
};
bool parse_incidents(const char* body, size_t n, Province& p);
// Keeps the bottlenecks of p.area (dir gives the area of each key).
bool parse_bottlenecks(const char* body, size_t n, const Directory& dir, Province& p);

// ---- /bemesh: the community settings a repeater's own packets show ----
enum Check : uint8_t { CHECK_UNKNOWN, CHECK_OK, CHECK_WARN };
constexpr int BEMESH_RULES = 8;
struct Bemesh { bool found; uint8_t state[BEMESH_RULES]; float value[BEMESH_RULES]; };
// False when the body is not the section; found = false when this key is not in it.
bool parse_bemesh(const char* body, size_t n, const char* pk, Bemesh& b);
const char* bemesh_label(int rule);
const char* bemesh_fix(int rule);   // the repeater command that fixes a warning, nullptr if none

// ---- /prefixes/suggest ----
struct Prefix { char prefix[5]; char tier[8]; float km; };
struct Prefixes { uint8_t n1, n2; Prefix one[6], two[4]; };
bool parse_prefixes(const char* body, size_t n, Prefixes& p);
const char* tier_fr(const char* tier);

// The score moves every 30 min and weighs 130 KB: fetch it only when ours is older than max_age_s.
bool score_due(const Overview& o, const char* area, uint32_t now, uint32_t max_age_s);

// Cuts s to at most max bytes, on a UTF-8 character boundary.
void cut_utf8(char* s, size_t max);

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
