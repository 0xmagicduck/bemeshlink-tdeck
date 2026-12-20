// Emoji offered by ui::emoji_picker; the table is generated with the fonts (tools/fonts/build.sh).
#pragma once

namespace ui {
struct EmojiCategory {
  const char* name;            // picker tab label
  const char* icon;            // first emoji, used as the tab glyph
  const char* const* emoji;    // UTF-8 strings, one code point each
  int count;
};
extern const EmojiCategory EMOJI_CATEGORIES[];
extern const int EMOJI_CATEGORY_COUNT;
}  // namespace ui
