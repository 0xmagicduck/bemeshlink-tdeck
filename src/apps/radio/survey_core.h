// Field survey logic with no LVGL or Arduino: the repeaters that answer a scan, the neighbours heard
// passively, 24 h of channel load and noise, the capture line, the report and the message that
// summarises it. Host-tested in tests/test_radio_survey.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string>

namespace radio {

// ---- "who hears me": zero-hop discovery answers, both directions ----
struct ScanHit {
  uint8_t key[32];
  float here, there;          // SNR dB: how we hear it, how it heard us
  int16_t rssi;               // of its answer here, 0 = unknown
  float weakest() const { return here < there ? here : there; }
};
struct Scan {
  static constexpr int N = 16;
  ScanHit hit[N];
  int n = 0;
  // Keeps the list ranked by the weaker direction (it limits the link); one entry per key.
  bool add(const uint8_t key[32], float here, float there, int16_t rssi);
  const ScanHit* find(const uint8_t key[32]) const;
};

// ---- neighbours: the stations whose transmissions reach this device (see maplive::heard_from) ----
struct Neighbour {
  static constexpr int HIST = 32;
  uint8_t id[4], id_len;      // public key prefix
  uint32_t count, last_ms;    // count 0 = empty entry
  float snr_sum, best, last, rssi;
  int8_t hist[HIST];          // SNR x4, ring
  uint8_t head, filled;
  float mean() const { return count ? snr_sum / count : 0; }
  float sample(int i) const { return hist[(head + HIST - filled + i) % HIST] / 4.0f; }   // 0 = oldest
};
struct Neighbours {
  static constexpr int N = 32;
  Neighbour e[N] = {};
  void note(const uint8_t* id, int id_len, float snr, float rssi, uint32_t now_ms);
  int count() const;
  int ranked(int* out, int max) const;   // indices, most frames first, then best mean SNR
};

// ---- 24 h of channel load, noise floor and signal, in 15 min slots ----
struct DayPoint {
  bool seen, has_rx, has_noise;   // seen: the device was running
  float load_pct;                 // received + sent airtime over the time listened
  float rssi, snr, noise;
  uint32_t packets;
};
struct DayStats {
  int slots;                      // slots seen, 0..Day::SLOTS
  float load_avg, load_peak;
  int peak_ago;                   // slots between the busiest one and now
  int noise_min, noise_avg, noise_max;   // dBm, 0 = never calibrated
  uint32_t packets;
};
class Day {
 public:
  static constexpr int SLOTS = 96;
  static constexpr uint32_t SLOT_MS = 15 * 60000;
  void rx(uint32_t now_ms, float rssi, float snr, uint32_t airtime_ms);
  void tx_total(uint32_t now_ms, uint32_t total_ms);   // cumulative counter, deltas are kept
  void noise(uint32_t now_ms, int dbm);                // once a minute; 0 only marks the time as listened
  DayPoint at(uint32_t now_ms, int i) const;           // 0 = 24 h ago, SLOTS - 1 = the current slot
  DayStats stats(uint32_t now_ms) const;
 private:
  struct Slot { uint32_t id, rx_ms, tx_ms, n, noise_n; float rssi, snr; int32_t noise; };
  Slot s_[SLOTS] = {};
  uint32_t tx_last_ = 0;
  bool tx_seen_ = false;
  Slot& slot(uint32_t now_ms);
};

// ---- capture (CSV on the SD card) ----
extern const char* const CAPTURE_HEADER;   // ends with '\n'
constexpr int CAPTURE_LINE = 768;
// One line per received frame: epoch,rssi,snr,len,type,route,hops,path,hex. Returns its length, 0 if it
// does not fit (CAPTURE_LINE bytes always do).
int capture_line(char* out, size_t max, uint32_t epoch, float rssi, float snr, const uint8_t* raw, int len);

// ---- report ----
struct ReportInfo {
  const char* node;
  const uint8_t* key;         // our public key (32 bytes)
  uint32_t epoch;
  bool has_pos;
  double lat, lon;
  float freq_mhz, bw_khz;
  uint8_t sf, cr;
  int8_t tx_dbm;
  uint32_t uptime_s, frames;
  float duty_pct;             // our transmit duty over the last hour
  const char* link_name;      // link test target, nullptr = none run
  int link_sent, link_ok;
};
// Name of the station whose key starts with id, "" when unknown.
typedef void (*NameFn)(const uint8_t* id, int id_len, char* out, size_t n);
std::string report_json(const ReportInfo& info, const Scan& scan, const Neighbours& nb, const Day& day,
                        uint32_t now_ms, NameFn name);
// The survey in one channel message of at most max - 1 bytes (UTF-8 never cut inside a character).
int report_message(char* out, size_t max, const Scan& scan, const char* best_name, int neighbours, const DayStats& day);
}  // namespace radio
