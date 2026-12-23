#include "palette.h"
#include <math.h>

namespace ui { namespace palette {

const Canvas CANVASES[] = {
  // true black: the panel's best contrast
  {"Noir OLED", 0x000000, 0x18181B, 0x27272A, 0x3F3F46, 0xFAFAFA, 0xA1A1AA, 0x71717A,
   0x4ADE80, 0xFB923C, 0xEF3340, 0x7DD3FC, false},
  {"Graphite", 0x181818, 0x282828, 0x383838, 0x505050, 0xF4F4F4, 0xB8B8B8, 0x909090,
   0x4ADE80, 0xFB923C, 0xFF5A65, 0x7DD3FC, false},
  {"Contraste élevé", 0x000000, 0x17171A, 0x303036, 0x8B8B93, 0xFFFFFF, 0xE4E4E7, 0xBDBDC6,
   0x5CF08F, 0xFFA552, 0xFF6068, 0x9ADFFF, false},
  {"Plein soleil", 0xFFFFFF, 0xF1F1F3, 0xE4E4E7, 0xB4B4BC, 0x09090B, 0x36363C, 0x55555E,
   0x166534, 0xA83E08, 0xC01822, 0x075985, true},
};
const int CANVAS_COUNT = sizeof(CANVASES) / sizeof(CANVASES[0]);

// No green, orange or red: those mean ok, warning and danger.
const Accent ACCENTS[] = {
  {"Jaune belge", 0xFDDA24, 0x8A5A00},
  {"Turquoise", 0x2DD4BF, 0x0F6B62},
  {"Azur", 0x4DB8FF, 0x075E9E},
  {"Lavande", 0xB4A0FF, 0x5B3FC4},
  {"Rose", 0xFF86C8, 0xA8256B},
  {"Lime", 0xBEF264, 0x466B0B},
  {"Neige", 0xE4E4E7, 0x27272A},
};
const int ACCENT_COUNT = sizeof(ACCENTS) / sizeof(ACCENTS[0]);

static double channel(uint32_t v) {
  double c = v / 255.0;
  return c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
static double luminance(uint32_t c) {
  return 0.2126 * channel(c >> 16 & 255) + 0.7152 * channel(c >> 8 & 255) + 0.0722 * channel(c & 255);
}
double contrast(uint32_t a, uint32_t b) {
  double x = luminance(a) + 0.05, y = luminance(b) + 0.05;
  return x > y ? x / y : y / x;
}
uint32_t on_color(uint32_t bg) { return contrast(bg, 0x000000) >= contrast(bg, 0xFFFFFF) ? 0x000000 : 0xFFFFFF; }
}}  // namespace ui::palette
