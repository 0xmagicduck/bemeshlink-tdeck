// SOURCES: src/ui/palette.cpp
// Every canvas and accent stays readable: text levels on screen and cards, content on the accent fill.
#include "ui/palette.h"
#include <assert.h>
#include <initializer_list>
#include <stdio.h>

using namespace ui::palette;

int main() {
  assert(CANVAS_COUNT >= 4 && ACCENT_COUNT >= 6);
  for (int i = 0; i < CANVAS_COUNT; i++) {
    const Canvas& c = CANVASES[i];
    for (uint32_t bg : {c.bg, c.surface}) {
      assert(contrast(c.text, bg) >= 7);
      assert(contrast(c.text_dim, bg) >= 4.5);
      assert(contrast(c.text_faint, bg) >= 3);
    }
    for (uint32_t s : {c.ok, c.warn, c.danger, c.info}) assert(contrast(s, c.bg) >= 4.5);
    for (int k = 0; k < ACCENT_COUNT; k++) {
      uint32_t a = c.light ? ACCENTS[k].light : ACCENTS[k].dark;
      assert(contrast(on_color(a), a) >= 4.5);   // text on a focused row
      assert(contrast(a, c.bg) >= 4.5);          // small marks on the screen
    }
  }
  puts("palette ok");
  return 0;
}
