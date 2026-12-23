// See msg_codec.h and FORMAT.md.
#include "msg_codec.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <ctype.h>

namespace msg {

int max_channel_bytes(const char* node_name) {
  return MAX_TEXT - (int)strlen(node_name ? node_name : "") - 2;   // "<name>: "
}

// ---------------------------------------------------------------- UTF-8
uint32_t utf8_next(const char*& p) {
  const uint8_t* s = (const uint8_t*)p;
  uint8_t c = s[0];
  if (c < 0x80) { p += 1; return c; }
  int n; uint32_t cp, min;
  if ((c & 0xE0) == 0xC0) { n = 1; cp = c & 0x1F; min = 0x80; }
  else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; min = 0x800; }
  else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; min = 0x10000; }
  else { p += 1; return 0xFFFD; }
  for (int i = 1; i <= n; i++) {
    if ((s[i] & 0xC0) != 0x80) { p += i; return 0xFFFD; }
    cp = (cp << 6) | (s[i] & 0x3F);
  }
  p += n + 1;
  if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0xFFFD;
  return cp;
}

size_t utf8_fit(const char* s, size_t max_bytes) {
  size_t n = strlen(s);
  if (n <= max_bytes) return n;
  n = max_bytes;
  while (n > 0 && (((uint8_t)s[n]) & 0xC0) == 0x80) n--;
  return n;
}

size_t utf8_cps(const char* s, size_t n) {
  const char* p = s;
  while (*p && n--) utf8_next(p);
  return (size_t)(p - s);
}

// ---------------------------------------------------------------- SHA-256
static const uint32_t K[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

static void sha_block(uint32_t h[8], const uint8_t* b) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)b[i * 4] << 24 | (uint32_t)b[i * 4 + 1] << 16 | (uint32_t)b[i * 4 + 2] << 8 | b[i * 4 + 3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = hh + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & bb) ^ (a & c) ^ (bb & c));
    hh = g; g = f; f = e; e = d + t1; d = c; c = bb; bb = a; a = t1 + t2;
  }
  h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  size_t i = 0;
  for (; i + 64 <= len; i += 64) sha_block(h, data + i);
  uint8_t tail[128] = {0};
  size_t rest = len - i;
  memcpy(tail, data + i, rest);
  tail[rest] = 0x80;
  size_t tl = rest + 1 + 8 <= 64 ? 64 : 128;
  uint64_t bits = (uint64_t)len * 8;
  for (int k = 0; k < 8; k++) tail[tl - 1 - k] = (uint8_t)(bits >> (8 * k));
  sha_block(h, tail);
  if (tl == 128) sha_block(h, tail + 64);
  for (int k = 0; k < 8; k++) {
    out[k * 4] = h[k] >> 24; out[k * 4 + 1] = h[k] >> 16; out[k * 4 + 2] = h[k] >> 8; out[k * 4 + 3] = h[k];
  }
}

static const char CROCKFORD[] = "0123456789abcdefghjkmnpqrstvwxyz";

void mc1_hash(const char* text, uint32_t ts, char out[9]) {
  size_t n = strlen(text);
  uint8_t buf[MAX_TEXT * 2 + 8];
  if (n > sizeof buf - 4) n = sizeof buf - 4;
  memcpy(buf, text, n);
  for (int i = 0; i < 4; i++) buf[n + i] = (uint8_t)(ts >> (8 * i));
  uint8_t d[32];
  sha256(buf, n + 4, d);
  uint64_t bits = 0;
  for (int i = 0; i < 5; i++) bits = bits << 8 | d[i];
  for (int i = 0; i < 8; i++) out[i] = CROCKFORD[(bits >> (35 - 5 * i)) & 31];
  out[8] = 0;
}

// Canonical Crockford char (O->0, I/L->1, case folded), 0 when invalid.
static char crockford_canon(char c) {
  c = (char)tolower((unsigned char)c);
  if (c == 'o') return '0';
  if (c == 'i' || c == 'l') return '1';
  if (c == 'u') return 0;
  if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) return c;
  return 0;
}

struct DartHash {
  uint32_t h = 0;
  void unit(uint32_t u) { h += u; h += h << 10; h ^= h >> 6; }
  // Feeds UTF-8 as UTF-16 code units; max_units < 0 = all.
  void utf16(const char* s, int max_units) {
    int fed = 0;
    while (*s && (max_units < 0 || fed < max_units)) {
      uint32_t cp = utf8_next(s);
      if (cp >= 0x10000) {
        cp -= 0x10000;
        unit(0xD800 + (cp >> 10)); fed++;
        if (max_units >= 0 && fed >= max_units) break;
        unit(0xDC00 + (cp & 0x3FF)); fed++;
      } else {
        unit(cp); fed++;
      }
    }
  }
  uint32_t finish() {
    h += h << 3; h ^= h >> 11; h += h << 15;
    h &= 0x3FFFFFFF;
    return h ? h : 1;
  }
};

uint16_t mco_hash(uint32_t ts, const char* sender, const char* text) {
  char num[12];
  snprintf(num, sizeof num, "%u", (unsigned)ts);
  DartHash d;
  d.utf16(num, -1);
  if (sender) d.utf16(sender, -1);
  d.utf16(text, 5);
  return (uint16_t)(d.finish() & 0xFFFF);
}

// ---------------------------------------------------------------- reactions
// MeshCore Open's emoji table, in wire order: quickEmojis, smileys, gestures, hearts, objects from
// zjs81/meshcore-open lib/widgets/emoji_picker.dart (MIT). The order is the wire format.
static const char* const MCO_EMOJI[] = {
  // quickEmojis (00..05)
  "\U0001F44D", "❤️", "\U0001F602", "\U0001F389", "\U0001F44F", "\U0001F525",
  // smileys (06..45)
  "\U0001F600", "\U0001F603", "\U0001F604", "\U0001F601", "\U0001F605", "\U0001F602",
  "\U0001F923", "\U0001F60A", "\U0001F607", "\U0001F642", "\U0001F643", "\U0001F609",
  "\U0001F60C", "\U0001F60D", "\U0001F970", "\U0001F618", "\U0001F617", "\U0001F619",
  "\U0001F61A", "\U0001F60B", "\U0001F61B", "\U0001F61D", "\U0001F61C", "\U0001F92A",
  "\U0001F928", "\U0001F9D0", "\U0001F913", "\U0001F60E", "\U0001F978", "\U0001F929",
  "\U0001F973", "\U0001F60F", "\U0001F612", "\U0001F61E", "\U0001F614", "\U0001F61F",
  "\U0001F615", "\U0001F641", "\U0001F623", "\U0001F616", "\U0001F62B", "\U0001F629",
  "\U0001F97A", "\U0001F622", "\U0001F62D", "\U0001F624", "\U0001F620", "\U0001F621",
  "\U0001F92C", "\U0001F92F", "\U0001F633", "\U0001F975", "\U0001F976", "\U0001F631",
  "\U0001F628", "\U0001F630", "\U0001F625", "\U0001F613", "\U0001F917", "\U0001F914",
  "\U0001F92D", "\U0001F92B", "\U0001F925", "\U0001F636",
  // gestures (46..66)
  "\U0001F44D", "\U0001F44E", "\U0001F44A", "✊", "\U0001F91B", "\U0001F91C",
  "\U0001F91E", "✌️", "\U0001F91F", "\U0001F918", "\U0001F44C", "\U0001F90C",
  "\U0001F90F", "\U0001F448", "\U0001F449", "\U0001F446", "\U0001F447", "☝️",
  "\U0001F44B", "\U0001F91A", "\U0001F590️", "✋", "\U0001F596", "\U0001F44F",
  "\U0001F64C", "\U0001F450", "\U0001F932", "\U0001F91D", "\U0001F64F", "✍️",
  "\U0001F485", "\U0001F933", "\U0001F4AA",
  // hearts (67..86)
  "❤️", "\U0001F9E1", "\U0001F49B", "\U0001F49A", "\U0001F499", "\U0001F49C",
  "\U0001F5A4", "\U0001F90D", "\U0001F90E", "\U0001F494", "❤️‍\U0001F525", "❤️‍\U0001FA79",
  "\U0001F495", "\U0001F49E", "\U0001F493", "\U0001F497", "\U0001F496", "\U0001F498",
  "\U0001F49D", "\U0001F49F", "\U0001F48C", "\U0001F4A2", "\U0001F4A5", "\U0001F4AB",
  "\U0001F4A6", "\U0001F4A8", "\U0001F573️", "\U0001F4AC", "\U0001F441️‍\U0001F5E8️", "\U0001F5E8️",
  "\U0001F5EF️", "\U0001F4AD",
  // objects (87..b7)
  "\U0001F389", "\U0001F38A", "\U0001F388", "\U0001F381", "\U0001F380", "\U0001FA85",
  "\U0001FA86", "\U0001F3C6", "\U0001F947", "\U0001F948", "\U0001F949", "⚽",
  "⚾", "\U0001F94E", "\U0001F3C0", "\U0001F3D0", "\U0001F3C8", "\U0001F3C9",
  "\U0001F3BE", "\U0001F94F", "\U0001F3B3", "\U0001F3CF", "\U0001F3D1", "\U0001F3D2",
  "\U0001F94D", "\U0001F3D3", "\U0001F3F8", "\U0001F94A", "\U0001F94B", "\U0001F945",
  "⛳", "\U0001F525", "⭐", "\U0001F31F", "✨", "⚡",
  "\U0001F4A1", "\U0001F526", "\U0001F3EE", "\U0001FA94", "\U0001F4F1", "\U0001F4BB",
  "⌚", "\U0001F4F7", "\U0001F4FA", "\U0001F4FB", "\U0001F3B5", "\U0001F3B6",
  "\U0001F680",
};
int mco_emoji_count() { return (int)(sizeof MCO_EMOJI / sizeof MCO_EMOJI[0]); }
const char* mco_emoji(int i) { return i >= 0 && i < mco_emoji_count() ? MCO_EMOJI[i] : nullptr; }

// One emoji, not prose: no character below U+2000 except keycap bases, and either the first code
// point is >= U+2000 or a VS16/keycap mark is present. Joined sequences (ZWJ, skin tones, flags)
// count as one base. Same intent as MeshCore Open's _looksLikeEmoji + single-grapheme check.
static bool looks_like_emoji(const char* e, size_t n) {
  if (n == 0 || n >= sizeof(Reaction::emoji)) return false;
  const char* p = e;
  const char* end = e + n;
  bool first = true, first_high = false, mark = false, after_zwj = false, ri_open = false;
  int bases = 0;
  while (p < end) {
    uint32_t cp = utf8_next(p);
    if (p > end) return false;
    if (first) { first_high = cp >= 0x2000; first = false; }
    if (cp == 0xFE0F || cp == 0x20E3) mark = true;
    if (cp == 0x200D) { after_zwj = true; continue; }
    if ((cp >= 0xFE00 && cp <= 0xFE0F) || cp == 0x20E3 || (cp >= 0x1F3FB && cp <= 0x1F3FF) ||
        (cp >= 0xE0020 && cp <= 0xE007F)) continue;
    if (after_zwj) { after_zwj = false; continue; }
    if (cp >= 0x1F1E6 && cp <= 0x1F1FF) {
      if (ri_open) { ri_open = false; continue; }
      ri_open = true; bases++; continue;
    }
    ri_open = false;
    if (cp < 0x2000 && !(cp == '#' || cp == '*' || (cp >= '0' && cp <= '9') || cp == 0xA9 || cp == 0xAE))
      return false;
    bases++;
  }
  return bases == 1 && (first_high || mark);
}

static bool copy_n(char* dst, size_t cap, const char* src, size_t n) {
  if (n >= cap) return false;
  memcpy(dst, src, n);
  dst[n] = 0;
  return true;
}

static bool parse_mco(const char* s, Reaction& r) {
  // r:<4 hex>:<2 hex>, lower case only (meshcore-open parseReactionOurs)
  if (strlen(s) != 9 || s[0] != 'r' || s[1] != ':' || s[6] != ':') return false;
  static const int HEX_AT[] = {2, 3, 4, 5, 7, 8};
  for (int i : HEX_AT)
    if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
  int idx = 0;
  sscanf(s + 7, "%2x", &idx);
  const char* e = mco_emoji(idx);
  if (!e) return false;
  r.kind = ReactKind::MCO;
  copy_n(r.emoji, sizeof r.emoji, e, strlen(e));
  copy_n(r.hash, sizeof r.hash, s + 2, 4);
  r.target[0] = 0;
  return true;
}

bool parse_reaction(const char* text, bool channel, Reaction& r) {
  memset(&r, 0, sizeof r);
  if (!text) return false;
  if (parse_mco(text, r)) return true;
  const char* nl = strrchr(text, '\n');
  if (!nl || strlen(nl + 1) != 8) return false;
  char hash[9];
  for (int i = 0; i < 8; i++) if (!(hash[i] = crockford_canon(nl[1 + i]))) return false;
  hash[8] = 0;
  const char* head = text;
  size_t head_len = (size_t)(nl - text);
  const char* at = nullptr;
  for (size_t i = 0; i + 1 < head_len; i++) if (head[i] == '@' && head[i + 1] == '[') { at = head + i; break; }
  if (channel) {
    if (!at) return false;
    const char* emoji; size_t emoji_len;
    const char* name; size_t name_len;
    if (at == head) {   // "@[name]emoji" (MeshCore One >= 1.4.1)
      const char* close = (const char*)memchr(at + 2, ']', head_len - 2);
      if (!close) return false;
      name = at + 2; name_len = (size_t)(close - name);
      emoji = close + 1; emoji_len = (size_t)(nl - emoji);
    } else {            // legacy "emoji@[name]"
      if (nl[-1] != ']') return false;
      emoji = head; emoji_len = (size_t)(at - head);
      name = at + 2; name_len = (size_t)(nl - 1 - name);
    }
    if (name_len == 0 || !copy_n(r.target, sizeof r.target, name, name_len)) return false;
    if (!looks_like_emoji(emoji, emoji_len) || !copy_n(r.emoji, sizeof r.emoji, emoji, emoji_len)) return false;
  } else {
    if (at) return false;
    if (!looks_like_emoji(head, head_len) || !copy_n(r.emoji, sizeof r.emoji, head, head_len)) return false;
  }
  memcpy(r.hash, hash, 9);
  r.kind = ReactKind::MC1;
  return true;
}

int build_reaction(char* out, size_t cap, bool channel, const char* emoji,
                   const char* target_sender, const char* target_text, uint32_t target_ts) {
  char h[9];
  mc1_hash(target_text, target_ts, h);
  int n = channel ? snprintf(out, cap, "@[%s]%s\n%s", target_sender ? target_sender : "", emoji, h)
                  : snprintf(out, cap, "%s\n%s", emoji, h);
  return n < 0 || (size_t)n >= cap ? -1 : n;
}

bool reaction_matches(const Reaction& r, const char* sender, const char* text, uint32_t ts) {
  if (r.kind == ReactKind::MC1) {
    if (sender && strcmp(r.target, sender) != 0) return false;
    char h[9];
    mc1_hash(text, ts, h);
    return memcmp(h, r.hash, 8) == 0;
  }
  if (r.kind == ReactKind::MCO) {
    char h[5];
    snprintf(h, sizeof h, "%04x", mco_hash(ts, sender, text));
    return memcmp(h, r.hash, 4) == 0;
  }
  return false;
}

// ---------------------------------------------------------------- replies
bool parse_reply(const char* text, Reply& out) {
  memset(&out, 0, sizeof out);
  if (!text || text[0] != '@' || text[1] != '[') return false;
  const char* close = strchr(text + 2, ']');
  if (!close || close == text + 2 || close[1] != '\n' || close[2] != '>') return false;
  const char* snip = close + 3;
  const char* nl = strchr(snip, '\n');
  if (!nl || !nl[1]) return false;
  if (!copy_n(out.name, sizeof out.name, text + 2, (size_t)(close - text - 2))) return false;
  size_t sl = (size_t)(nl - snip);
  if (sl >= sizeof out.snippet) sl = utf8_fit(snip, sizeof out.snippet - 1);
  copy_n(out.snippet, sizeof out.snippet, snip, sl);
  out.body = nl + 1;
  return true;
}

int build_reply_prefix(char* out, size_t cap, const char* name, const char* quoted) {
  // Strip a leading mention (MentionUtilities.leadingMentionRegex: ^@\[[^\]]+\]\s*).
  if (quoted[0] == '@' && quoted[1] == '[') {
    const char* close = strchr(quoted + 2, ']');
    if (close && close > quoted + 2) {
      quoted = close + 1;
      while (*quoted == ' ' || *quoted == '\n' || *quoted == '\t' || *quoted == '\r') quoted++;
    }
  }
  size_t ten = utf8_cps(quoted, 10);
  const char* more = quoted[ten] ? ".." : "";
  int n = snprintf(out, cap, "@[%s]\n>%.*s%s\n", name, (int)ten, quoted, more);
  return n < 0 || (size_t)n >= cap ? -1 : n;
}

// ---------------------------------------------------------------- mentions
static bool name_eq(const char* a, size_t alen, const char* b) {
  if (!b || strlen(b) != alen || !alen) return false;
  for (size_t i = 0; i < alen; i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
  return true;
}

int find_mentions(const char* text, const char* my_name, Span* out, int max) {
  int n = 0;
  for (const char* p = text; *p && n < max; p++) {
    if (p[0] != '@' || p[1] != '[') continue;
    const char* close = strchr(p + 2, ']');
    if (!close || close == p + 2) continue;
    const char* nl = (const char*)memchr(p + 2, '\n', (size_t)(close - p - 2));
    if (nl) continue;
    out[n].start = (uint16_t)(p - text);
    out[n].len = (uint16_t)(close + 1 - p);
    out[n].me = name_eq(p + 2, (size_t)(close - p - 2), my_name);
    n++;
    p = close;
  }
  return n;
}

bool mentions_me(const char* text, const char* my_name) {
  Span s[8];
  int n = find_mentions(text, my_name, s, 8);
  for (int i = 0; i < n; i++) if (s[i].me) return true;
  return false;
}

void split_channel_text(const char* text, char* sender, size_t cap, const char** body) {
  const char* sep = strstr(text, ": ");
  if (!sep || (size_t)(sep - text) >= cap || sep == text) {
    if (cap) sender[0] = 0;
    *body = text;
    return;
  }
  copy_n(sender, cap, text, (size_t)(sep - text));
  *body = sep + 2;
}

// ---------------------------------------------------------------- presentation
uint8_t color_index(const char* name, uint8_t n) {
  uint32_t h = 2166136261u;   // FNV-1a
  for (const char* p = name; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  return n ? (uint8_t)(h % n) : 0;
}

void relative_time(char* out, size_t cap, uint32_t now, uint32_t ts, const Clock& n, const Clock& t) {
  static const char* const DAYS[] = {"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam."};
  static const char* const MONTHS[] = {"janv.", "févr.", "mars", "avr.", "mai", "juin",
                                       "juil.", "août", "sept.", "oct.", "nov.", "déc."};
  if (ts == 0) { snprintf(out, cap, "%s", ""); return; }
  int32_t ago = (int32_t)(now - ts);
  if (ago < 60) { snprintf(out, cap, "à l’instant"); return; }
  if (ago < 3600) { snprintf(out, cap, "%d min", (int)(ago / 60)); return; }
  int days = (n.year - t.year) * 365 + (n.yday - t.yday);
  if (days <= 0) { snprintf(out, cap, "%02d:%02d", t.hour, t.min); return; }
  if (days == 1) { snprintf(out, cap, "hier"); return; }
  if (days < 7) { snprintf(out, cap, "%s", DAYS[t.wday % 7]); return; }
  snprintf(out, cap, "%d %s", t.mday, MONTHS[t.mon % 12]);
}

// ---------------------------------------------------------------- keys and links
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int base64_encode(const uint8_t* in, size_t len, char* out, size_t cap) {
  size_t need = (len + 2) / 3 * 4;
  if (need + 1 > cap) return -1;
  size_t o = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < len ? in[i + 1] << 8 : 0) | (i + 2 < len ? in[i + 2] : 0);
    out[o++] = B64[v >> 18 & 63];
    out[o++] = B64[v >> 12 & 63];
    out[o++] = i + 1 < len ? B64[v >> 6 & 63] : '=';
    out[o++] = i + 2 < len ? B64[v & 63] : '=';
  }
  out[o] = 0;
  return (int)o;
}

int base64_decode(const char* in, uint8_t* out, size_t cap) {
  uint32_t v = 0; int bits = 0; size_t o = 0;
  for (const char* p = in; *p; p++) {
    if (*p == '=') break;
    const char* k = strchr(B64, *p);
    if (!k || !*p) return -1;
    v = v << 6 | (uint32_t)(k - B64);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= cap) return -1;
      out[o++] = (uint8_t)(v >> bits);
    }
  }
  return (int)o;
}

static int hexval(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c = (char)tolower((unsigned char)c);
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool normalize_psk(const char* in, char* b64, size_t cap) {
  char s[96];
  size_t n = 0;
  for (const char* p = in; *p && n < sizeof s - 1; p++) if (!isspace((unsigned char)*p)) s[n++] = *p;
  s[n] = 0;
  uint8_t key[48];
  int len = -1;
  bool hex = (n == 32 || n == 64);
  for (size_t i = 0; hex && i < n; i++) if (hexval(s[i]) < 0) hex = false;
  if (hex) {
    len = (int)n / 2;
    for (int i = 0; i < len; i++) key[i] = (uint8_t)(hexval(s[2 * i]) << 4 | hexval(s[2 * i + 1]));
  } else {
    len = base64_decode(s, key, sizeof key);
  }
  if (len != 16 && len != 32) return false;
  return base64_encode(key, (size_t)len, b64, cap) > 0;
}

int channel_link(char* out, size_t cap, const char* name, const uint8_t* secret, int secret_len) {
  size_t o = 0;
  auto put = [&](const char* s) { while (*s && o + 1 < cap) out[o++] = *s++; };
  put("meshcore://channel/add?name=");
  for (const uint8_t* p = (const uint8_t*)name; *p && o + 4 < cap; p++) {
    if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') out[o++] = (char)*p;
    else { snprintf(out + o, 4, "%%%02X", *p); o += 3; }
  }
  put("&secret=");
  for (int i = 0; i < secret_len && o + 3 < cap; i++) { snprintf(out + o, 3, "%02x", secret[i]); o += 2; }
  out[o < cap ? o : cap - 1] = 0;
  return (int)o;
}

void hashtag_name(const char* in, char* out, size_t cap) {
  size_t o = 0;
  while (*in == ' ' || *in == '#') in++;
  if (cap < 2) { if (cap) out[0] = 0; return; }
  out[o++] = '#';
  for (; *in && o + 1 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if (c == ' ') { if (out[o - 1] != '-') out[o++] = '-'; }
    else out[o++] = (char)tolower(c);
  }
  if (((unsigned char)*in & 0xC0) == 0x80) {   // cut inside a character: drop its first bytes too
    while (o > 1 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--;
    o--;
  }
  while (o > 1 && out[o - 1] == '-') o--;
  out[o] = 0;
}

// ---------------------------------------------------------------- links
// Bytes of the link character at p, 0 when it ends the link. Latin-1 / Latin Extended-A letters stay in
// ("wiki/Liège"); an emoji, « », a no-break space or other symbols end it.
static int url_char(const char* p) {
  unsigned char c = (unsigned char)*p;
  if (c < 0x80) return c > 0x20 && c < 0x7F && c != '<' && c != '>' && c != '"';
  const char* q = p;
  uint32_t cp = utf8_next(q);
  return cp >= 0xC0 && cp <= 0x17F && cp != 0xD7 && cp != 0xF7 ? (int)(q - p) : 0;
}

static int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c |= 0x20;
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool parse_mesh_link(const char* url, MeshLink& out) {
  while (*url == ' ') url++;
  out = MeshLink{};
  out.type = 1;
  if (!strncasecmp(url, "meshcore://channel/add?", 23)) { out.channel = true; url += 23; }
  else if (!strncasecmp(url, "meshcore://contact/add?", 23)) url += 23;
  else return false;
  while (*url) {
    size_t n = strcspn(url, "&");
    const char* eq = (const char*)memchr(url, '=', n);
    if (eq) {
      size_t kl = eq - url, vl = n - kl - 1;
      const char* v = eq + 1;
      while (vl && (v[vl - 1] == ' ' || v[vl - 1] == '\n')) vl--;
      auto is = [&](const char* k) { return strlen(k) == kl && !strncmp(url, k, kl); };
      if (is("name")) {   // percent-decoded, '+' = space, cut on a character boundary
        char raw[128];
        size_t o = 0;
        for (size_t i = 0; i < vl && o < sizeof raw - 1; i++) {
          if (v[i] == '%' && i + 2 < vl && hex_nibble(v[i + 1]) >= 0 && hex_nibble(v[i + 2]) >= 0) {
            raw[o++] = (char)(hex_nibble(v[i + 1]) << 4 | hex_nibble(v[i + 2]));
            i += 2;
          } else raw[o++] = v[i] == '+' ? ' ' : v[i];
        }
        raw[o] = 0;
        size_t fit = utf8_fit(raw, sizeof out.name - 1);
        memcpy(out.name, raw, fit);
        out.name[fit] = 0;
      } else if (is("type")) {
        out.type = vl == 1 && v[0] >= '1' && v[0] <= '4' ? (uint8_t)(v[0] - '0') : 0;
      } else if (is("secret") || is("public_key")) {
        if (vl != 32 && vl != 64) return false;
        for (size_t i = 0; i < vl; i += 2) {
          int a = hex_nibble(v[i]), b = hex_nibble(v[i + 1]);
          if (a < 0 || b < 0) return false;
          out.key[i / 2] = (uint8_t)(a << 4 | b);
        }
        out.key_len = (int)vl / 2;
      }
    }
    url += n;
    if (*url) url++;
  }
  bool key_ok = out.channel ? out.key_len != 0 : out.key_len == 32;
  return out.name[0] && key_ok && out.type;
}

// "50.84660" at p: sign, 1-3 digits, a dot, at least 3 decimals. Advances p.
static bool coord(const char*& p, double& out) {
  const char* s = p;
  if (*s == '-') s++;
  int ip = 0;
  while (isdigit((unsigned char)*s)) { s++; ip++; }
  if (ip < 1 || ip > 3 || *s != '.') return false;
  s++;
  int fp = 0;
  while (isdigit((unsigned char)*s)) { s++; fp++; }
  if (fp < 3) return false;
  out = atof(p);
  p = s;
  return true;
}

bool find_coords(const char* text, double& lat, double& lon) {
  for (const char* s = text; *s; s++) {
    if (s != text && (isdigit((unsigned char)s[-1]) || s[-1] == '.' || s[-1] == '-')) continue;
    const char* p = s;
    double a, b;
    if (!coord(p, a)) continue;
    bool sep = false;
    while (*p == ' ' || *p == ',' || *p == ';') { sep = true; p++; }
    if (!sep || !coord(p, b)) continue;
    if (*p == '.' && isdigit((unsigned char)p[1])) continue;
    if (a < -90 || a > 90 || b < -180 || b > 180 || (a == 0 && b == 0)) continue;
    lat = a;
    lon = b;
    return true;
  }
  return false;
}

int find_links(const char* text, Link* out, int max) {
  static const char* const START[] = {"https://", "http://", "meshcore://", "www."};
  int n = 0;
  size_t i = 0;
  while (text[i] && n < max) {
    unsigned char prev = i ? (unsigned char)text[i - 1] : ' ';
    size_t pre = 0;
    bool www = false;
    if (!isalnum(prev) && !strchr("./@-_:", prev))   // a link starts a word: not "xhttp://", not "a.www.b"
      for (const char* s : START)
        if (!strncasecmp(text + i, s, strlen(s))) { pre = strlen(s); www = s[0] == 'w'; break; }
    if (!pre) { i++; continue; }
    size_t e = i + pre;
    while (int k = url_char(text + e)) e += k;
    while (e > i + pre) {   // the sentence's punctuation, and a closing bracket only when unbalanced
      char c = text[e - 1];
      if (strchr(".,;:!?'", c)) { e--; continue; }
      if (c != ')' && c != ']') break;
      char o = c == ')' ? '(' : '[';
      int bal = 0;
      for (size_t k = i; k < e; k++) bal += text[k] == o ? 1 : text[k] == c ? -1 : 0;
      if (bal >= 0) break;
      e--;
    }
    size_t len = e - i, enc = len + (www ? 8 : 0);
    for (size_t k = i; k < e; k++) if ((unsigned char)text[k] >= 0x80) enc += 2;   // "%XX" in the QR
    if (e > i + pre && enc <= (size_t)MAX_URL) out[n++] = Link{(uint16_t)i, (uint16_t)len, www};
    i = e > i + pre ? e : i + pre;
  }
  return n;
}

int link_url(const char* text, const Link& l, char* out, size_t cap) {
  size_t o = 0;
  auto put = [&](char c) { if (o + 1 < cap) out[o] = c; o++; };
  if (l.www) for (const char* p = "https://"; *p; p++) put(*p);
  bool scheme = !l.www;   // lower-cased up to ':': "HTTP://" scans everywhere
  for (int k = 0; k < l.len; k++) {
    unsigned char c = (unsigned char)text[l.start + k];
    if (c == ':') scheme = false;
    if (c < 0x80) { put(scheme ? (char)tolower(c) : (char)c); continue; }
    static const char HEX[] = "0123456789ABCDEF";   // percent-encoded: some phone scanners mangle raw UTF-8
    put('%'); put(HEX[c >> 4]); put(HEX[c & 15]);
  }
  if (cap) out[o < cap ? o : cap - 1] = 0;
  return (int)o;
}

void link_short(const char* text, const Link& l, char* out, size_t cap, int max_chars) {
  const char* s = text + l.start;
  int n = l.len;
  static const char* const SCHEME[] = {"https://", "http://"};
  for (const char* p : SCHEME)
    if (!strncasecmp(s, p, strlen(p))) { s += strlen(p); n -= (int)strlen(p); break; }
  if (n > 4 && !strncasecmp(s, "www.", 4)) { s += 4; n -= 4; }
  for (int k = 0; k < n; k++) if (s[k] == '?' || s[k] == '#') { n = k ? k : n; break; }   // where it goes, not the query
  if (n > 1 && s[n - 1] == '/') n--;
  if (n <= max_chars) { snprintf(out, cap, "%.*s", n, s); return; }
  int host = 0;
  while (host < n && s[host] != '/') host++;
  int tail = max_chars - host - 2;   // "host/…tail", the ellipsis counted as one character
  auto cont = [](char c) { return ((unsigned char)c & 0xC0) == 0x80; };   // never cut inside a UTF-8 letter
  if (tail < 6) {
    int m = max_chars - 1;
    while (m > 0 && cont(s[m])) m--;
    snprintf(out, cap, "%.*s…", m, s);
  } else {
    const char* t = s + n - tail;
    while (tail > 0 && cont(*t)) { t++; tail--; }
    const char* slash = (const char*)memchr(t, '/', tail);
    if (slash && slash < s + n - 1) { tail -= (int)(slash - t); t = slash; }   // whole path segments
    snprintf(out, cap, "%.*s/…%.*s", host, s, tail, t);
  }
}

int qr_modules(int len) {
  static const uint8_t CAP[] = {14, 26, 42, 62, 84, 106, 122, 152, 180};   // byte mode, ECC M, versions 1-9
  for (int v = 0; v < 9; v++) if (len <= CAP[v]) return 21 + 4 * v;
  return 0;
}

Retry next_retry(int attempt_done, bool has_path) {
  if (attempt_done + 1 >= MAX_ATTEMPTS) return Retry::GiveUp;
  if (!has_path) return Retry::Flood;
  return attempt_done + 1 >= MAX_ATTEMPTS - 1 ? Retry::Flood : Retry::Direct;
}

void heard_add(Heard& h, const uint8_t* id, uint8_t id_len, uint8_t hops, bool direct, float snr) {
  if (h.repeats < 255) h.repeats++;
  if (!id_len || id_len > 3) return;
  int8_t s4 = (int8_t)(snr * 4 < -128 ? -128 : snr * 4 > 127 ? 127 : snr * 4);
  for (int i = 0; i < h.n; i++) {
    Relay& r = h.r[i];
    if (r.id_len != id_len || memcmp(r.id, id, id_len)) continue;
    if (hops < r.hops) r.hops = hops;
    if (direct && (!r.direct || s4 > r.snr4)) { r.direct = true; r.snr4 = s4; }
    return;
  }
  if (h.n >= (int)(sizeof h.r / sizeof h.r[0])) return;
  Relay& r = h.r[h.n++];
  memcpy(r.id, id, id_len);
  r.id_len = id_len; r.hops = hops; r.direct = direct; r.snr4 = direct ? s4 : 0;
}

// Next code point folded for search: lower case, Latin-1 / Latin Extended-A accents dropped.
static uint32_t fold_next(const char*& p) {
  uint32_t c = utf8_next(p);
  if (c < 0x80) return (c >= 'A' && c <= 'Z') ? c + 32 : c;
  static const char L1[] = "aaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00E0..U+00FF (æ a, ø o, þ t, ÷ kept apart)
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7) c += 0x20;
  if (c >= 0xE0 && c <= 0xFF && c != 0xF7) return (uint8_t)L1[c - 0xE0];
  if (c >= 0x100 && c <= 0x17F) {             // Latin Extended-A: pairs of upper/lower
    static const char A[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
    uint32_t k = c - 0x100;
    return (uint8_t)A[k];   // generated from Unicode decompositions (base letter)
  }
  return c;
}

bool fold_contains(const char* text, const char* needle) {
  if (!needle || !*needle) return true;
  for (const char* start = text; *start; utf8_next(start)) {
    const char* t = start;
    const char* n = needle;
    bool match = true;
    while (*n) if (!*t || fold_next(t) != fold_next(n)) { match = false; break; }
    if (match) return true;
  }
  return false;
}
}  // namespace msg
