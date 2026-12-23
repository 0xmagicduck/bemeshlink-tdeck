// Theme data: canvas variants and accent colours (pure, host-tested in tests/test_palette.cpp).
#pragma once
#include <stdint.h>

namespace ui { namespace palette {

struct Canvas {
  const char* name;
  uint32_t bg, surface, surface2, line, text, text_dim, text_faint;
  uint32_t ok, warn, danger, info;
  bool light;
};
// An accent has one tone per kind of canvas: bright on dark, deep on white.
struct Accent { const char* name; uint32_t dark, light; };

extern const Canvas CANVASES[];
extern const int CANVAS_COUNT;
extern const Accent ACCENTS[];
extern const int ACCENT_COUNT;

double contrast(uint32_t a, uint32_t b);   // WCAG ratio, 1 to 21
uint32_t on_color(uint32_t bg);            // black or white, whichever reads better on bg
}}  // namespace ui::palette
