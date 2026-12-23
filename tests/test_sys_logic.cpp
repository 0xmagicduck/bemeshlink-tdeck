// Pure platform decisions (core/sys_logic.h) and the power-off hook list (core/power.h).
#include <assert.h>
#include <stdio.h>
#include "core/sys_logic.h"

using namespace syslogic;

int main() {
  assert(needs_new_pin(0, 123456, false));
  assert(needs_new_pin(0, 123456, true));         // reset to 0 from the phone app: draw again
  assert(needs_new_pin(123456, 123456, false));   // the shared default already stored on the device
  assert(!needs_new_pin(123456, 123456, true));   // chosen by the user after the migration
  assert(!needs_new_pin(482913, 123456, false));  // an existing personal PIN is kept
  puts("sys logic ok");
  return 0;
}
