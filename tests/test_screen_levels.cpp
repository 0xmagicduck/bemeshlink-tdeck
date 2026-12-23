#include "core/screen_levels.h"
#include <assert.h>
#include <stdio.h>

int main() {
  using namespace power;
  assert(screen_level(12, false, false) == 12);
  assert(screen_level(12, true, false) == 4);
  assert(screen_level(12, false, true) == 3);
  assert(screen_level(12, true, true) == 3);
  assert(screen_level(1, true, true) == 1);
  assert(kbd_level(64, false, true) == 24);
  assert(kbd_level(0, false, true) == 0);
  assert(kbd_level(200, true, false) == 0);
  puts("screen levels ok");
  return 0;
}
