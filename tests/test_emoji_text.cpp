// Host tests for emoji sequence composition (display of flags, skin tones, ZWJ, keycaps).
// SOURCES: src/ui/emoji_text.cpp src/ui/fonts/emoji_seq.cpp
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "ui/emoji_text.h"

// The one sequence the composed text holds, as code points; 0 when it is not a single PUA glyph
// followed by the rest.
static int composed(const char* in, char* out, size_t cap, const uint32_t*& seq, int& n) {
  size_t len = emoji::compose(in, out, cap);
  assert(len <= strlen(in));
  const uint8_t* s = (const uint8_t*)out;
  if (s[0] != 0xF3) return 0;   // U+F0000..U+FFFFF start with F3
  uint32_t cp = (uint32_t)(s[0] & 7) << 18 | (uint32_t)(s[1] & 0x3F) << 12 | (uint32_t)(s[2] & 0x3F) << 6 | (s[3] & 0x3F);
  seq = emoji::sequence_of(cp, n);
  return seq ? 1 : 0;
}

int main() {
  char out[128];
  const uint32_t* seq;
  int n;

  // Belgian flag in front of a name: one glyph, the name untouched.
  assert(composed("\U0001F1E7\U0001F1EAArborisis", out, sizeof out, seq, n));
  assert(n == 2 && seq[0] == 0x1F1E7 && seq[1] == 0x1F1EA && !strcmp(out + 4, "Arborisis"));

  // Skin tone, keycap with and without FE0F, rainbow flag (FE0F inside), family (ZWJ).
  assert(composed("\U0001F44D\U0001F3FD!", out, sizeof out, seq, n) && n == 2 && seq[1] == 0x1F3FD && !strcmp(out + 4, "!"));
  assert(composed("1️⃣", out, sizeof out, seq, n) && n == 2 && seq[0] == '1' && seq[1] == 0x20E3 && !out[4]);
  assert(composed("1⃣", out, sizeof out, seq, n) && n == 2);
  assert(composed("\U0001F3F3️‍\U0001F308", out, sizeof out, seq, n) && n == 3 && !out[4]);
  assert(composed("\U0001F468‍\U0001F469‍\U0001F467", out, sizeof out, seq, n) && n == 5 && !out[4]);

  // Two flags in a row pair up from the start.
  emoji::compose("\U0001F1E7\U0001F1EA\U0001F1EB\U0001F1F7", out, sizeof out);
  assert(strlen(out) == 8);

  // Nothing to do: plain text, accents, a lone emoji, digits, a pair of indicators that is no flag.
  const char* same[] = {"Bonjour à tous", "123 # *", "❤️ merci", "\U0001F600", "\U0001F1E6\U0001F1E6"};
  for (const char* s : same) {
    emoji::compose(s, out, sizeof out);
    assert(!strcmp(out, s));
  }
  assert(!emoji::may_compose("Bonjour à tous") && emoji::may_compose("\U0001F1E7\U0001F1EA"));

  // A small buffer truncates cleanly.
  char tiny[6];
  emoji::compose("ab\U0001F1E7\U0001F1EAcd", tiny, sizeof tiny);
  assert(!strcmp(tiny, "ab"));
  // recently used emoji: front, no duplicate, bounded
  char rec[64] = "";
  emoji::recent_push(rec, sizeof rec, "\U0001F44D", 3);
  emoji::recent_push(rec, sizeof rec, "\U0001F1E7\U0001F1EA", 3);
  emoji::recent_push(rec, sizeof rec, "\U0001F44D", 3);
  assert(!strcmp(rec, "\U0001F44D \U0001F1E7\U0001F1EA"));
  emoji::recent_push(rec, sizeof rec, "a", 3);
  emoji::recent_push(rec, sizeof rec, "b", 3);
  assert(!strcmp(rec, "b a \U0001F44D"));
  char small[8] = "abc def";
  emoji::recent_push(small, sizeof small, "xy", 5);
  assert(!strcmp(small, "xy abc"));

  printf("emoji text: ok (%d sequences)\n", emoji::SEQ_COUNT);
  return 0;
}
