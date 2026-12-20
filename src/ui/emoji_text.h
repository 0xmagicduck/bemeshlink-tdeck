// Emoji sequences for display. LVGL draws one code point at a time, so what phones send as several
// (flags 🇧🇪, skin tones 👍🏽, families and other ZWJ sequences, keycaps 1️⃣) is rewritten, for display
// only, into one private-use code point that the colour emoji font (emoji_font.cpp) has an image for.
// Plain C++ (tests/test_emoji_text.cpp). Tables: src/ui/fonts/emoji_seq.cpp (tools/fonts/build_emoji.py).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace emoji {

constexpr uint32_t PUA_BASE = 0xF0000;   // sequence i is drawn as PUA_BASE + i
extern const uint32_t SEQ_CP[];          // sequences, sorted, FE0F left out, concatenated
extern const uint16_t SEQ_START[];       // SEQ_COUNT + 1 offsets into SEQ_CP
extern const int SEQ_COUNT;

// True when text may hold a sequence (any code point from U+2000 up): the cheap test before compose.
bool may_compose(const char* text);
// Writes text with every known sequence replaced; the result is never longer than the input, so
// cap = strlen(text) + 1 is enough. Returns the length written.
size_t compose(const char* text, char* out, size_t cap);
// Recently used list, items separated by spaces: moves item to the front, drops a duplicate and keeps at
// most max items (whole items only, within cap).
void recent_push(char* list, size_t cap, const char* item, int max);

// The code points of the sequence drawn as pua; nullptr when pua is not one.
const uint32_t* sequence_of(uint32_t pua, int& n);
}  // namespace emoji
