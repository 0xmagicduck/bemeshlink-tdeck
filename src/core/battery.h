// Battery gauge and time prediction, plain C++ (tests/test_battery.cpp).
//
// The T-Deck only gives the cell voltage (no fuel gauge, no charge pin). The gauge smooths it, maps
// it to a percentage on a resting Li-ion curve, keeps the percentage from creeping back up while
// discharging (the voltage recovers when the load drops), and predicts the time left from how fast
// the percentage actually falls: a least-squares slope over the last hour, blended with the drain
// learned on earlier days until enough of this session is known.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace battery {

uint8_t percent_of_mv(uint16_t mv);   // resting curve, 0-100

class Gauge {
 public:
  // learned_drain: %/h from earlier sessions (0 = none yet).
  void begin(float learned_drain) { learned_ = learned_drain; }
  // One reading (every few seconds). usb: a charger is known to be attached; a charger the board
  // cannot see shows as a lasting jump of the reading, and counts as charging too.
  void feed(uint16_t mv, uint32_t now_s, bool usb);
  uint8_t percent() const { return pct_; }
  bool charging() const { return charging_; }
  // Minutes until empty (discharging) or full (charging); -1 when it cannot be said yet.
  int minutes_left() const;
  float drain_per_hour() const;   // %/h, current best estimate (0 = unknown)
  float learned() const { return learned_; }   // to persist now and then

 private:
  static constexpr int N = 40;    // samples, one every SAMPLE_S
  static constexpr uint32_t SAMPLE_S = 120;
  float slope_per_hour() const;   // least squares over the history, %/h (negative = falling)
  void reset_history();
  float ema_mv_ = 0;
  uint8_t pct_ = 0;
  bool charging_ = false, have_ = false, inferred_ = false;
  uint8_t jump_ = 0;
  float learned_ = 0;
  uint32_t t_[N] = {};
  float p_[N] = {};
  int n_ = 0, head_ = 0;
  uint32_t last_sample_ = 0;
};

// "≈ 7 h 20" / "≈ 45 min"; "" when minutes < 0.
void fmt_minutes(char* out, size_t cap, int minutes);
}  // namespace battery
