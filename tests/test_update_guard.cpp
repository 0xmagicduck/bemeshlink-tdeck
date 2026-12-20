// Boot guard decisions (core/ota.h): count the boots of a new firmware, go back after three that never
// reached the 60 s confirmation, forget an update the bootloader did not boot.
#include <assert.h>
#include <stdio.h>
#include "core/ota.h"

using namespace ota::guard;

static State fresh() { return State{true, 0, "app1", "app0"}; }

int main() {
  // nothing pending: nothing to do, whatever runs
  State s{false, 0, "", ""};
  assert(on_boot(s, "app0") == Action::None && !s.pending);

  // a healthy update: first boot counted, then the app confirms (pending cleared by the caller)
  s = fresh();
  assert(on_boot(s, "app1") == Action::Count && s.boots == 1 && s.pending);

  // a crashing update: boots 1..3 are attempts, the 4th boot goes back
  s = fresh();
  for (int i = 1; i <= MAX_FAILED_BOOTS; i++) assert(on_boot(s, "app1") == Action::Count && s.boots == i);
  assert(on_boot(s, "app1") == Action::Rollback && !s.pending);
  assert(on_boot(s, "app0") == Action::None);   // back on the old image: stays quiet

  // the old image booted instead (bootloader fallback, set_boot failed, USB flash): forget the update
  s = fresh();
  assert(on_boot(s, "app0") == Action::Abandon && !s.pending);
  s = fresh();
  s.boots = 2;
  assert(on_boot(s, "app0") == Action::Abandon);

  // counters survive across boots through the caller's storage
  s = fresh();
  on_boot(s, "app1");
  State stored = s;
  assert(on_boot(stored, "app1") == Action::Count && stored.boots == 2);
  puts("update guard: ok");
  return 0;
}
