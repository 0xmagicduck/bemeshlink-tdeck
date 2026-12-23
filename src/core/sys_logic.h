// Pure decisions of the platform layer, host-tested (tests/test_sys_logic.cpp).
#pragma once
#include <stdint.h>

namespace syslogic {

// The build-time pairing PIN is public, so every device draws its own. A stored build default is
// replaced once only: a user who picks it on purpose afterwards keeps it.
inline bool needs_new_pin(uint32_t stored, uint32_t build_default, bool already_drawn) {
  return stored == 0 || (!already_drawn && stored == build_default);
}

}  // namespace syslogic
