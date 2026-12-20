#pragma once
#include <stdint.h>

namespace gps {
struct Fix {
  bool valid;
  double lat, lon;
  float alt_m, speed_kmh, course_deg, hdop;
  uint8_t sats;
  uint32_t epoch;   // UTC seconds of the fix, 0 if unknown
};
bool present();       // a receiver answered on the UART
bool enabled();
void set_enabled(bool on);
Fix fix();
}  // namespace gps
