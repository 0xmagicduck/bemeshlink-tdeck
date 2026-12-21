// The wardrive session: GPS-paced pings on #brumesh-wardrive, node discoveries, passive hearings, the
// persisted upload queue and the trail file. No LVGL: the screen (wardrive.cpp) only reads this state.
// Runs from the app's bg_loop, so a session keeps going when the user leaves the screen.
#pragma once
#include <stdint.h>
#include "wd_core.h"
#include "core/gps.h"
#include "core/mesh_api.h"

namespace wds {

enum class Phase : uint8_t { Off, WaitFix, Privacy, Waiting, Pinging, Discovering };

struct Result {
  uint32_t ts;                      // epoch seconds of the ping
  double lat, lon;
  int n;                            // entries in heard: echoes, then discovery answers
  wd::Heard heard[wd::MAX_HEARD];
  bool manual, disc;                // disc: a discovery request went out with this ping
  int unique() const;               // distinct repeaters (an echo and an answer from one count once)
  bool best_snr(float& out) const;  // best SNR heard here, false when none was measured
};

struct Stats {
  uint32_t started, ended;          // epoch seconds; ended = 0 while running
  uint32_t pings, answered;         // answered: at least one repeater heard the ping
  uint32_t repeaters;               // distinct repeaters this session
  float dist_m;
};

// One repeater over the whole session (bounded at 64, saved with the session).
struct Repeater {
  char id[9];                       // hop id, as in wd::Heard
  uint8_t key[8];                   // key prefix: from a discovery answer, else from the contacts
  uint8_t key_len;                  // 0 = unknown
  bool has_snr, has_remote, has_pos;
  uint16_t heard;                   // pings it heard
  float snr, remote_snr;            // best SNR here / best SNR it heard us at (discovery answers)
  float far_m;                      // farthest ping it heard, from its advertised position (has_pos)
  uint32_t last_ts;                 // epoch seconds of the last ping it heard
  int32_t lat_e6, lon_e6;           // its advertised position (has_pos)
};

struct Config {
  uint16_t dist_m;                  // automatic ping every ... metres
  uint16_t every_s;                 // and at the latest every ... seconds while moving (0 = off)
  uint16_t privacy_m;               // no ping within ... metres of home (0 = off)
  bool disc;                        // a node discovery after each ping
  bool skip_covered;                // no automatic ping where this session already pinged
  bool sound;                       // a short tune when each ping ends
  bool auto_upload;
  bool has_home;
  double home_lat, home_lon;
};

struct Queue {
  uint32_t items;                   // waiting on the device
  uint32_t uploaded;                // received by bemeshlink.app, ever (saved)
  uint32_t lost;                    // dropped: queue full, or refused for good by the server
  bool busy, online;
  uint32_t retry_in_s;              // after a failure
  int last_status;                  // HTTP status of the last attempt, 0 = none yet, < 0 = no connection
};

void boot();
void loop();
bool running();
void start();                       // a new session: counters and trail start over
void stop();
// Manual ping: 0 = sent, > 0 = seconds to wait, -1 = not now (no session, no fix, in the
// privacy zone or a ping in progress).
int ping_now();
Phase phase();
wd::Verdict verdict();              // the scheduler's last decision, for the countdown
bool skipped();                     // the last automatic ping due was skipped: already measured there
bool moving();                      // the odometer stepped lately: the GPS speed is not just jitter
uint32_t phase_left_ms();           // Pinging / Discovering
const Result& live();               // the ping being listened to
int history_count();
const Result& history(int i);       // 0 = newest
const Stats& stats();
int repeater_count();
const Repeater& repeater(int i);    // in the order first heard
// The contact behind a repeater: by key prefix when known, else by its hop id.
bool find_contact(const char* id, const uint8_t* key, int key_len, mesh_api::Contact& out);
Queue queue();
bool upload_now();
Config& config();
void save_config();
bool set_home_here();
gps::Fix fix();
bool fix_ok(const gps::Fix& f);
uint32_t changes();                 // increments whenever the state shown on screen changes

constexpr const char* TRAIL_PATH = "/wardrive/trail.csv";
}  // namespace wds
