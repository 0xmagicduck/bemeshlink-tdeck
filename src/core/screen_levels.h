// What the screen and the keyboard light get from the user's levels, economy and night applied.
// Pure (tests/test_screen_levels.cpp).
#pragma once
#include <stdint.h>

namespace power {
constexpr uint8_t ECO_BRIGHT = 4, NIGHT_BRIGHT = 3, NIGHT_KBD = 24;
inline uint8_t screen_cap(bool eco, bool night) { return night ? NIGHT_BRIGHT : eco ? ECO_BRIGHT : 16; }
inline uint8_t screen_level(uint8_t user, bool eco, bool night) {
  uint8_t cap = screen_cap(eco, night);
  return user > cap ? cap : user;
}
inline uint8_t kbd_level(uint8_t user, bool eco, bool night) {   // dimmed at night, not off: that is when it helps
  if (eco) return 0;
  return night && user > NIGHT_KBD ? NIGHT_KBD : user;
}
}  // namespace power
