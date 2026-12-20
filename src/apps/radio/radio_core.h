// Radio app logic with no LVGL or Arduino: MeshCore frame decoding, LoRa airtime, EU duty-cycle
// sub-bands, signal history and French number formatting. Host-tested in tests/test_radio_core.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace radio {

// ---- LoRa time on air (Semtech SX126x datasheet, explicit header, CRC on) ----
// MeshCore uses a 32-symbol preamble up to SF8 and 16 above (RadioLibWrapper::preambleLengthForSF).
uint16_t meshcore_preamble(uint8_t sf);
// cr is the MeshCore/RadioLib value 5..8 (coding rate 4/5..4/8). Low data rate optimisation is on
// when a symbol lasts 16 ms or more, as RadioLib does. Returns microseconds.
uint32_t lora_airtime_us(int len, uint8_t sf, float bw_khz, uint8_t cr, uint16_t preamble);
inline uint32_t meshcore_airtime_ms(int len, uint8_t sf, float bw_khz, uint8_t cr) {
  return (lora_airtime_us(len, sf, bw_khz, cr, meshcore_preamble(sf)) + 500) / 1000;
}

// ---- EU 863-870 MHz sub-bands (ERC 70-03 annex 1, non-specific SRD) ----
struct SubBand { const char* name; float lo_mhz, hi_mhz, duty_pct; };
// The sub-band that holds the whole channel (freq +- bw/2), or nullptr outside them.
const SubBand* eu_subband(float freq_mhz, float bw_khz);

// ---- MeshCore frame header (Packet::writeTo layout) ----
enum Route : uint8_t { ROUTE_T_FLOOD = 0, ROUTE_FLOOD = 1, ROUTE_DIRECT = 2, ROUTE_T_DIRECT = 3 };
enum PayloadType : uint8_t {
  PT_REQ = 0, PT_RESPONSE, PT_TXT_MSG, PT_ACK, PT_ADVERT, PT_GRP_TXT, PT_GRP_DATA, PT_ANON_REQ,
  PT_PATH, PT_TRACE, PT_MULTIPART, PT_CONTROL, PT_RAW_CUSTOM = 15,
};
constexpr int PT_COUNT = 16;

struct Frame {
  uint8_t header, route, type, version;
  bool transport;             // transport codes present (scoped flood or direct)
  uint16_t codes[2];
  uint8_t hash_size, hops;    // path: hops hashes of hash_size bytes
  const uint8_t* path;
  const uint8_t* payload;
  int payload_len;
};
// false on a malformed frame (bad path encoding, truncated, empty payload).
bool decode(const uint8_t* raw, int len, Frame& out);
bool is_flood(uint8_t route);
const char* type_name(uint8_t type);    // "Annonce", "Message"... (French, short)
const char* type_long(uint8_t type);    // one-line explanation
const char* route_name(uint8_t route);  // "Diffusion" / "Direct"

// Advert payload: pub key, timestamp, signature, then app data (flags, lat/lon, name).
struct Advert { char name[33]; uint8_t node_type; bool has_pos; double lat, lon; uint32_t ts; };
bool decode_advert(const uint8_t* payload, int len, Advert& out);

// Repeater status reply (simple_repeater RepeaterStats, after the 4-byte tag), little endian.
struct RepeaterStatus {
  uint16_t batt_mv, tx_queue;
  int16_t noise_floor, last_rssi;
  float last_snr;            // what the repeater measured on the last frame it received
  uint32_t rx, tx, airtime_s, uptime_s, rx_errors;
};
bool decode_status(const uint8_t* data, int len, RepeaterStatus& out);

// ---- signal history: 10 s buckets over 10 minutes, tx airtime per minute over one hour ----
class History {
 public:
  static constexpr int BUCKETS = 60, BUCKET_MS = 10000, TX_MINUTES = 60;
  void rx(uint32_t now_ms, float rssi, float snr, uint32_t airtime_ms);
  // Feed the radio's cumulative tx airtime (ms) regularly; deltas land in per-minute buckets.
  void tx_total(uint32_t now_ms, uint32_t total_ms);
  // Oldest first, BUCKETS values each; NAN-free: buckets without packets report has=false.
  bool bucket(uint32_t now_ms, int i, float& rssi, float& snr, int& count) const;
  int packets_last_minute(uint32_t now_ms) const;
  float rx_busy_pct(uint32_t now_ms) const;     // received airtime / 10 min
  float tx_duty_pct(uint32_t now_ms) const;     // sent airtime / last hour
 private:
  struct B { uint32_t slot; float rssi, snr; uint16_t n; uint32_t air_ms; };
  B b_[BUCKETS] = {};
  uint32_t tx_slot_[TX_MINUTES] = {}, tx_ms_[TX_MINUTES] = {};
  uint32_t tx_last_ = 0;
  bool tx_seen_ = false;
  void roll(uint32_t now_ms);
};

// ---- formatting ----
// "7,3" style decimals, ASCII minus. Returns out.
char* fmt_dec(char* out, size_t n, double v, int decimals);
// "12 345" thin grouping with a regular space.
char* fmt_int(char* out, size_t n, uint32_t v);
const char* compass_point(float deg);   // "N", "NE", "E"... French: "O" for west
}  // namespace radio
