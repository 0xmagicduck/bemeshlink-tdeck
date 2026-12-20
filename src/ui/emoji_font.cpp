// Colour emoji fonts (Noto Color Emoji, tools/fonts/build_emoji.py), the fallback of every text font:
// bml_emoji_14 (16 px images, for 12-14 px text) and bml_emoji_20 (20 px, 18-28 px text and the picker).
// Images are 16-colour palettes, decoded per glyph into a small ARGB8888 buffer: LVGL draws an image
// glyph straight away inside the letter callback, and no image cache is configured (LV_CACHE_DEF_SIZE 0).
//
// Sequences (flags, skin tones, ZWJ) become one private-use code point at display time: lv_label_set_text,
// lv_label_set_text_fmt and lv_span_set_text are wrapped by the linker (-Wl,--wrap, platformio.ini and
// sim/build.sh) to run emoji::compose. A textarea's own label is left alone: its text is what gets sent.
#include <lvgl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "ui/emoji_text.h"

#ifndef BML_FONT_DIR
#error "BML_FONT_DIR must name src/ui/fonts (build flags)"
#endif

// The blobs go into read-only data as they are (flash on the device).
asm(".pushsection .rodata\n"
    ".balign 4\n.global bml_emoji16_blob\nbml_emoji16_blob:\n.incbin \"" BML_FONT_DIR "/emoji16.bin\"\n"
    ".balign 4\n.global bml_emoji20_blob\nbml_emoji20_blob:\n.incbin \"" BML_FONT_DIR "/emoji20.bin\"\n"
    ".popsection\n");
extern "C" const uint8_t bml_emoji16_blob[], bml_emoji20_blob[];

namespace {

constexpr int MAX_W = 32;

struct Ctx {
  const uint8_t* blob;
  int8_t descent;                 // pixels below the text baseline
  uint32_t px[MAX_W * 20];        // decoded glyph, ARGB8888
  lv_image_dsc_t img;
};
Ctx g_sm{bml_emoji16_blob, 3, {}, {}};
Ctx g_lg{bml_emoji20_blob, 4, {}, {}};

uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// Glyph bytes for cp, nullptr when the blob has none.
const uint8_t* find(const uint8_t* blob, uint32_t cp) {
  int lo = 0, hi = blob[6] | blob[7] << 8;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    uint32_t c = rd32(blob + 8 + 8 * mid);
    if (c == cp) return blob + rd32(blob + 12 + 8 * mid);
    if (c < cp) lo = mid + 1; else hi = mid;
  }
  return nullptr;
}

bool zero_width(uint32_t cp) {
  return cp == 0x200D || cp == 0xFE0E || cp == 0xFE0F || (cp >= 0xE0020 && cp <= 0xE007F);
}

bool get_dsc(const lv_font_t* font, lv_font_glyph_dsc_t* d, uint32_t cp, uint32_t) {
  const Ctx& c = *(const Ctx*)font->dsc;
  d->is_placeholder = 0;
  d->ofs_x = 0;
  if (zero_width(cp)) {
    d->adv_w = d->box_w = d->box_h = 0;
    d->ofs_y = 0;
    d->format = LV_FONT_GLYPH_FORMAT_NONE;
    return true;
  }
  const uint8_t* g = find(c.blob, cp);
  if (!g || g[0] > MAX_W) return false;
  d->adv_w = g[0] + 1;
  d->box_w = g[0];
  d->box_h = c.blob[4];
  d->ofs_y = -c.descent;
  d->format = LV_FONT_GLYPH_FORMAT_IMAGE;
  d->gid.index = (uint32_t)(g - c.blob);
  return true;
}

const void* get_bitmap(lv_font_glyph_dsc_t* d, lv_draw_buf_t*) {
  Ctx& c = *(Ctx*)d->resolved_font->dsc;
  const uint8_t* g = c.blob + d->gid.index;
  int w = g[0], h = c.blob[4], n = g[1];
  uint32_t pal[16];
  for (int i = 0; i < n && i < 16; i++) {
    const uint8_t* e = g + 2 + 3 * i;
    uint16_t v = (uint16_t)(e[0] | e[1] << 8);
    uint32_t r = (v >> 11) & 31, gr = (v >> 5) & 63, b = v & 31;
    pal[i] = (uint32_t)e[2] << 24 | (r << 3 | r >> 2) << 16 | (gr << 2 | gr >> 4) << 8 | (b << 3 | b >> 2);
  }
  const uint8_t* idx = g + 2 + 3 * n;
  for (int i = 0; i < w * h; i++) {
    uint8_t k = (idx[i / 2] >> (i & 1 ? 0 : 4)) & 15;
    c.px[i] = k < n ? pal[k] : 0;
  }
  lv_image_cache_drop(&c.img);   // same descriptor, new pixels
  memset(&c.img, 0, sizeof c.img);
  c.img.header.magic = LV_IMAGE_HEADER_MAGIC;
  c.img.header.cf = LV_COLOR_FORMAT_ARGB8888;
  c.img.header.w = (uint32_t)w;
  c.img.header.h = (uint32_t)h;
  c.img.header.stride = (uint32_t)w * 4;
  c.img.data = (const uint8_t*)c.px;
  c.img.data_size = (uint32_t)(w * h * 4);
  return &c.img;
}
}  // namespace

extern const lv_font_t bml_emoji_14;
const lv_font_t bml_emoji_14 = {
    .get_glyph_dsc = get_dsc,
    .get_glyph_bitmap = get_bitmap,
    .release_glyph = nullptr,
    .line_height = 16,
    .base_line = 3,
    .subpx = LV_FONT_SUBPX_NONE,
    .kerning = LV_FONT_KERNING_NONE,
    .underline_position = 0,
    .underline_thickness = 0,
    .dsc = &g_sm,
    .fallback = nullptr,
    .user_data = nullptr,
};
extern const lv_font_t bml_emoji_20;
const lv_font_t bml_emoji_20 = {
    .get_glyph_dsc = get_dsc,
    .get_glyph_bitmap = get_bitmap,
    .release_glyph = nullptr,
    .line_height = 20,
    .base_line = 4,
    .subpx = LV_FONT_SUBPX_NONE,
    .kerning = LV_FONT_KERNING_NONE,
    .underline_position = 0,
    .underline_thickness = 0,
    .dsc = &g_lg,
    .fallback = nullptr,
    .user_data = nullptr,
};

// ---------------------------------------------------------------- display-time composition
extern "C" {
void __real_lv_label_set_text(lv_obj_t* obj, const char* text);
void __real_lv_span_set_text(lv_span_t* span, const char* text);

void __wrap_lv_label_set_text(lv_obj_t* obj, const char* text) {
  lv_obj_t* parent = obj ? lv_obj_get_parent(obj) : nullptr;
  if (!text || !emoji::may_compose(text) || (parent && lv_obj_check_type(parent, &lv_textarea_class))) {
    __real_lv_label_set_text(obj, text);
    return;
  }
  size_t n = strlen(text) + 1;
  char* buf = (char*)lv_malloc(n);
  if (!buf) { __real_lv_label_set_text(obj, text); return; }
  emoji::compose(text, buf, n);
  __real_lv_label_set_text(obj, buf);
  lv_free(buf);
}

void __wrap_lv_label_set_text_fmt(lv_obj_t* obj, const char* fmt, ...) {
  va_list ap, ap2;
  va_start(ap, fmt);
  va_copy(ap2, ap);
  int n = vsnprintf(nullptr, 0, fmt, ap);
  va_end(ap);
  char* buf = n >= 0 ? (char*)lv_malloc((size_t)n + 1) : nullptr;
  if (buf) {
    vsnprintf(buf, (size_t)n + 1, fmt, ap2);
    __wrap_lv_label_set_text(obj, buf);
    lv_free(buf);
  }
  va_end(ap2);
}

void __wrap_lv_span_set_text(lv_span_t* span, const char* text) {
  if (!text || !emoji::may_compose(text)) { __real_lv_span_set_text(span, text); return; }
  size_t n = strlen(text) + 1;
  char* buf = (char*)lv_malloc(n);
  if (!buf) { __real_lv_span_set_text(span, text); return; }
  emoji::compose(text, buf, n);
  __real_lv_span_set_text(span, buf);
  lv_free(buf);
}
}
