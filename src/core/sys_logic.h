// Pure decisions of the platform layer, host-tested (tests/test_sys_logic.cpp).
#pragma once
#include <stdint.h>

namespace syslogic {

// The build-time pairing PIN is public, so every device draws its own. A stored build default is
// replaced once only: a user who picks it on purpose afterwards keeps it.
inline bool needs_new_pin(uint32_t stored, uint32_t build_default, bool already_drawn) {
  return stored == 0 || (!already_drawn && stored == build_default);
}

// esp_reset_reason_t, for people.
inline const char* reset_text(int reason) {
  switch (reason) {
    case 1: return "Mise sous tension";
    case 3: return "Redémarrage demandé";
    case 4: return "Plantage";
    case 5: case 6: case 7: return "Blocage (chien de garde)";
    case 8: return "Réveil après extinction";
    case 9: return "Tension trop basse";
    default: return "Cause inconnue";
  }
}

}  // namespace syslogic
