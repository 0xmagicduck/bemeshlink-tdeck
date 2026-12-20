// Text helpers with no LVGL dependency (host-tested in tests/test_design_text.cpp).
#include <stdint.h>
#include <string.h>

namespace ui {

static uint32_t decode(const char*& p) {
  const uint8_t* s = (const uint8_t*)p;
  uint32_t c = s[0];
  int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
  if (n == 2) c &= 0x1F; else if (n == 3) c &= 0x0F; else if (n == 4) c &= 0x07;
  for (int i = 1; i < n; i++) {
    if ((s[i] & 0xC0) != 0x80) { n = 1; c = s[0]; break; }   // malformed: pass the byte through
    c = (c << 6) | (s[i] & 0x3F);
  }
  p += n;
  return c;
}

static int encode(uint32_t c, char* o) {
  if (c < 0x80) { o[0] = (char)c; return 1; }
  if (c < 0x800) { o[0] = (char)(0xC0 | (c >> 6)); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
  if (c < 0x10000) {
    o[0] = (char)(0xE0 | (c >> 12)); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F));
    return 3;
  }
  o[0] = (char)(0xF0 | (c >> 18)); o[1] = (char)(0x80 | ((c >> 12) & 0x3F));
  o[2] = (char)(0x80 | ((c >> 6) & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F));
  return 4;
}

static uint32_t upper(uint32_t c) {
  if (c >= 'a' && c <= 'z') return c - 32;
  if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
  if (c == 0xFF) return 0x178;
  // Latin Extended-A pairs upper/lower on even/odd code points, except the 0x139-0x148 and
  // 0x179-0x17E runs where the upper case is odd.
  if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) return c & ~1u;
  if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c : c - 1;
  return c;
}

void upper_utf8(const char* in, char* out, int len) {
  int o = 0;
  while (in && *in) {
    char buf[4];
    int n = encode(upper(decode(in)), buf);
    if (o + n > len - 1) break;
    memcpy(out + o, buf, n);
    o += n;
  }
  if (len > 0) out[o] = 0;
}

static bool is_letter_or_digit(uint32_t c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= 0xC0 && c <= 0x17F && c != 0xD7 && c != 0xF7);
}

// Words for initials: letters/digits runs; "(...)" is skipped (a place, a note). Short all-caps
// codes such as "BE", "BRU", "RPT" are skipped too, unless nothing else is left.
void initials(const char* name, char* out) {
  uint32_t first[8];
  bool code[8];
  int n = 0, depth = 0;
  bool in_word = false;
  int len = 0, caps = 0;
  const char* p = name ? name : "";
  while (true) {
    uint32_t c = *p ? decode(p) : 0;
    bool alnum = c && is_letter_or_digit(c);
    if (alnum && depth == 0) {
      if (!in_word && n < 8) { first[n] = c; len = 0; caps = 0; in_word = true; }
      len++;
      if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) caps++;
    } else {
      if (in_word && n < 8) { code[n] = len <= 3 && caps == len; n++; }
      in_word = false;
      if (c == '(') depth++;
      else if (c == ')' && depth) depth--;
    }
    if (!c) break;
  }
  int kept = 0;
  for (int i = 0; i < n; i++) kept += !code[i];
  int o = 0, got = 0;
  for (int i = 0; i < n && got < 2; i++) {
    if (kept && code[i]) continue;
    o += encode(upper(first[i]), out + o);
    got++;
  }
  if (!got) { out[0] = '?'; o = 1; }
  out[o] = 0;
}

uint32_t name_hash(const char* name) {
  uint32_t h = 2166136261u;
  for (const char* p = name ? name : ""; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  return h;
}
}  // namespace ui
