// Pure platform decisions (core/sys_logic.h) and the power-off hook list (core/power.h).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "core/power.h"
#include "core/sys_logic.h"

using namespace syslogic;

int main() {
  assert(needs_new_pin(0, 123456, false));
  assert(needs_new_pin(0, 123456, true));         // reset to 0 from the phone app: draw again
  assert(needs_new_pin(123456, 123456, false));   // the shared default already stored on the device
  assert(!needs_new_pin(123456, 123456, true));   // chosen by the user after the migration
  assert(!needs_new_pin(482913, 123456, false));  // an existing personal PIN is kept

  static int order;
  power::at_off([] { order = order * 10 + 1; });
  power::at_off([] { order = order * 10 + 2; });
  power::flush();
  assert(order == 12);
  for (int i = 0; i < 20; i++) power::at_off([] {});   // a full list drops, never overflows
  assert(power::g_off_n == 8);
  assert(strcmp(reset_text(6), "Blocage (chien de garde)") == 0);
  assert(strcmp(reset_text(42), "Cause inconnue") == 0);
  puts("sys logic ok");
  return 0;
}
