// What the screen and the keyboard light get from the user's levels, economy and night applied.
// Pure (tests/test_screen_levels.cpp).
#pragma once
#include <stdint.h>

namespace power {
constexpr uint8_t ECO_BRIGHT = 4, NIGHT_BRIGHT = 3, NIGHT_KBD = 24;
inline uint8_t screen_level(uint8_t user, bool eco, bool night) {
  if (night && user > NIGHT_BRIGHT) return NIGHT_BRIGHT;
  return eco && user > ECO_BRIGHT ? ECO_BRIGHT : user;
}
inline uint8_t kbd_level(uint8_t user, bool eco, bool night) {   // dimmed at night, not off: that is when it helps
  if (eco) return 0;
  return night && user > NIGHT_KBD ? NIGHT_KBD : user;
}
}  // namespace power
