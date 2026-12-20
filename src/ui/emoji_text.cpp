#include "ui/emoji_text.h"
#include <string.h>

namespace emoji {

static constexpr int MAX_SEQ = 10;   // longest sequence is 9 (build_emoji.py prints it)

static uint32_t next(const char*& p) {
  const uint8_t* s = (const uint8_t*)p;
  uint32_t c = s[0];
  int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
  if (!n) { p++; return 0xFFFD; }
  if (n > 1) c &= 0x3F >> (n - 1);
  for (int i = 1; i < n; i++) {
    if ((s[i] & 0xC0) != 0x80) { p++; return 0xFFFD; }
    c = (c << 6) | (s[i] & 0x3F);
  }
  p += n;
  return c;
}

// Sequence i compared with key[0..n): <0, 0 or >0.
static int cmp(int i, const uint32_t* key, int n) {
  int len = SEQ_START[i + 1] - SEQ_START[i];
  const uint32_t* s = &SEQ_CP[SEQ_START[i]];
  for (int k = 0; k < len && k < n; k++)
    if (s[k] != key[k]) return s[k] < key[k] ? -1 : 1;
  return len - n;
}

// First sequence not below key[0..n).
static int lower_bound(const uint32_t* key, int n) {
  int lo = 0, hi = SEQ_COUNT;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (cmp(mid, key, n) < 0) lo = mid + 1; else hi = mid;
  }
  return lo;
}

bool may_compose(const char* text) {
  for (const uint8_t* p = (const uint8_t*)text; *p; p++) if (*p >= 0xE2) return true;
  return false;
}

size_t compose(const char* text, char* out, size_t cap) {
  size_t o = 0;
  const char* p = text;
  while (*p && o + 1 < cap) {
    const char* start = p;
    uint32_t key[MAX_SEQ];
    const char* end[MAX_SEQ];
    key[0] = next(p);
    end[0] = p;
    int n = 1;
    int i = lower_bound(key, 1);
    if (i < SEQ_COUNT && SEQ_CP[SEQ_START[i]] == key[0]) {   // something starts with this code point
      const char* q = p;
      while (*q && n < MAX_SEQ) {
        const char* before = q;
        uint32_t c = next(q);
        if (c == 0xFE0F) { end[n - 1] = q; continue; }   // phones send it or not: not part of the key
        if (c < 0x80 && !(c >= '0' && c <= '9') && c != '#' && c != '*') { q = before; break; }
        key[n] = c;
        end[n++] = q;
      }
      for (int len = n; len >= 2; len--) {
        int j = lower_bound(key, len);
        if (j >= SEQ_COUNT || cmp(j, key, len)) continue;
        uint32_t cp = PUA_BASE + (uint32_t)j;   // 4 bytes in UTF-8: never more than the sequence
        if (o + 4 >= cap) { out[o] = 0; return o; }
        out[o++] = (char)(0xF0 | (cp >> 18));
        out[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[o++] = (char)(0x80 | (cp & 0x3F));
        p = end[len - 1];
        start = nullptr;
        break;
      }
    }
    if (!start) continue;
    size_t len = (size_t)(p - start);
    if (o + len >= cap) break;
    memcpy(out + o, start, len);
    o += len;
  }
  out[o] = 0;
  return o;
}

void recent_push(char* list, size_t cap, const char* item, int max) {
  size_t il = strlen(item);
  if (!il || il + 1 >= cap || strchr(item, ' ')) return;
  char out[512];
  size_t o = 0;
  if (cap > sizeof out) cap = sizeof out;
  memcpy(out, item, il);
  o = il;
  int n = 1;
  for (const char* p = list; *p && n < max;) {
    while (*p == ' ') p++;
    const char* e = p;
    while (*e && *e != ' ') e++;
    size_t len = (size_t)(e - p);
    if (len && !(len == il && !memcmp(p, item, il))) {
      if (o + 1 + len + 1 > cap) break;
      out[o++] = ' ';
      memcpy(out + o, p, len);
      o += len;
      n++;
    }
    p = e;
  }
  out[o] = 0;
  memcpy(list, out, o + 1);
}

const uint32_t* sequence_of(uint32_t pua, int& n) {
  if (pua < PUA_BASE || pua >= PUA_BASE + (uint32_t)SEQ_COUNT) return nullptr;
  int i = (int)(pua - PUA_BASE);
  n = SEQ_START[i + 1] - SEQ_START[i];
  return &SEQ_CP[SEQ_START[i]];
}
}  // namespace emoji
