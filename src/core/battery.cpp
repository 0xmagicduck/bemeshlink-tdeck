#include "core/battery.h"
#include <stdio.h>

namespace battery {

uint8_t percent_of_mv(uint16_t v) {
  // Resting Li-ion curve (mV -> %), linear between points.
  static const uint16_t mv[] = {3300, 3600, 3700, 3750, 3800, 3850, 3900, 4000, 4100, 4200};
  static const uint8_t pc[] = {0, 5, 15, 30, 45, 55, 65, 80, 92, 100};
  if (v <= mv[0]) return 0;
  for (int i = 1; i < 10; i++)
    if (v < mv[i]) return (uint8_t)(pc[i - 1] + (pc[i] - pc[i - 1]) * (v - mv[i - 1]) / (mv[i] - mv[i - 1]));
  return 100;
}

void Gauge::reset_history() { n_ = head_ = 0; last_sample_ = 0; }

void Gauge::feed(uint16_t mv, uint32_t now_s, bool usb) {
  if (!mv) return;
  if (!have_) { ema_mv_ = mv; have_ = true; }
  else ema_mv_ += 0.15f * ((float)mv - ema_mv_);
  uint8_t raw = percent_of_mv((uint16_t)(ema_mv_ + 0.5f));
  // a charger the board cannot see: the reading jumps and stays up (or falls back when unplugged)
  bool jump = inferred_ ? raw + 6 <= pct_ : !usb && !charging_ && raw >= pct_ + 6;
  jump_ = jump ? (uint8_t)(jump_ + 1) : 0;
  if (jump_ >= 6) { inferred_ = !inferred_; jump_ = 0; }
  if (usb) inferred_ = false;
  bool chg = usb || inferred_;
  if (chg != charging_) { charging_ = chg; pct_ = raw; reset_history(); }   // the trend starts again
  // while discharging the reading only goes down (load changes make the voltage bounce back up)
  else if (charging_ ? raw > pct_ : raw < pct_) pct_ = raw;
  else if (!n_) pct_ = raw;

  if (n_ && now_s - last_sample_ < SAMPLE_S) return;
  last_sample_ = now_s;
  t_[head_] = now_s;
  p_[head_] = ema_mv_ ? (float)percent_of_mv((uint16_t)(ema_mv_ + 0.5f)) : (float)pct_;
  head_ = (head_ + 1) % N;
  if (n_ < N) n_++;
  // learn the drain once half an hour of discharge is known
  float s = slope_per_hour();
  if (!charging_ && n_ >= 15 && s < 0) learned_ = learned_ > 0 ? learned_ + 0.2f * (-s - learned_) : -s;
}

float Gauge::slope_per_hour() const {
  if (n_ < 2) return 0;
  double st = 0, sp = 0, stt = 0, stp = 0;
  uint32_t t0 = t_[(head_ - n_ + N) % N];
  for (int k = 0; k < n_; k++) {
    int i = (head_ - n_ + k + N) % N;
    double t = (t_[i] - t0) / 3600.0, p = p_[i];
    st += t; sp += p; stt += t * t; stp += t * p;
  }
  double d = n_ * stt - st * st;
  if (d <= 1e-9) return 0;
  return (float)((n_ * stp - st * sp) / d);
}

float Gauge::drain_per_hour() const {
  float s = slope_per_hour();
  float w = n_ >= 15 ? 1.0f : n_ / 15.0f;   // trust this session more as its history grows
  float now_drain = s < 0 ? -s : 0;
  if (learned_ <= 0) return n_ >= 10 ? now_drain : 0;
  return w * now_drain + (1 - w) * learned_;
}

int Gauge::minutes_left() const {
  if (charging_) {
    float rise = slope_per_hour();
    if (pct_ >= 100) return 0;
    if (n_ < 8 || rise <= 0.5f) return -1;
    return (int)((100 - pct_) / rise * 60);
  }
  float d = drain_per_hour();
  if (d < 0.2f) return -1;   // too flat to say (or not enough history)
  return (int)(pct_ / d * 60);
}

void fmt_minutes(char* out, size_t cap, int m) {
  if (m < 0) { if (cap) out[0] = 0; return; }
  if (m < 60) snprintf(out, cap, "≈ %d min", m < 1 ? 1 : m);
  else if (m < 600) snprintf(out, cap, "≈ %d h %02d", m / 60, m % 60 / 10 * 10);
  else snprintf(out, cap, "≈ %d h", (m + 30) / 60);
}
}  // namespace battery
