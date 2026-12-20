#include "core/kbd_matrix.h"

namespace kbd {

// Layout of the stock keyboard firmware (LilyGo T-Deck examples/Keyboard_ESP32C3): [column][row].
static const char KEYS[5][7] = {
    {'q', 'w', 0, 'a', 0, ' ', 0},        // row 2 sym, row 4 alt, row 6 mic
    {'e', 's', 'd', 'p', 'x', 'z', 0},    // row 6 left shift
    {'r', 'g', 't', 0, 'v', 'c', 'f'},    // row 3 right shift
    {'u', 'h', 'y', 0, 'b', 'n', 'j'},    // row 3 enter
    {'o', 'l', 'i', 0, '$', 'm', 'k'},    // row 3 backspace
};
static const char SYMS[5][7] = {
    {'#', '1', 0, '*', 0, 0, '0'},
    {'2', '4', '5', '@', '8', '7', 0},
    {'3', '/', '(', 0, '?', '9', '6'},
    {'_', ':', ')', 0, '!', ',', ';'},
    {'+', '"', '-', 0, 0, '.', '\''},
};
static bool down(const uint8_t b[5], int c, int r) { return (b[c] >> r) & 1; }

uint32_t key_mode_code(uint8_t c) {
  if (c == 0x0D) return ENTER;
  if (c == 0x08) return BACKSPACE;
  if (c >= 0x20 && c < 0x7F) return c;
  return 0;
}

void Reader::feed(const uint8_t b[5], uint32_t now, Emit emit, void* ctx) {
  bool any = b[0] | b[1] | b[2] | b[3] | b[4];
  switch (mode_) {
    case Mode::Raw: raw(b, now, emit, ctx); return;
    case Mode::Key:
      if (uint32_t k = key_mode_code(b[0])) emit(k, ctx);
      return;
    case Mode::Unknown:
      if (has_pend_) {
        bool same = true;
        for (int i = 0; i < 5; i++) same = same && b[i] == pend_[i];
        if (same) {                      // still down: a matrix
          mode_ = Mode::Raw;
          has_pend_ = false;
          raw(pend_, pend_at_, emit, ctx);
          raw(b, now, emit, ctx);
          return;
        }
        // there once: a character (key mode pads the other bytes with zeros)
        mode_ = Mode::Key;
        has_pend_ = false;
        if (uint32_t k = key_mode_code(pend_[0])) emit(k, ctx);
        if (uint32_t k = key_mode_code(b[0])) emit(k, ctx);
        return;
      }
      if (any && (b[1] | b[2] | b[3] | b[4])) {   // key mode only ever fills the first byte
        mode_ = Mode::Raw;
        raw(b, now, emit, ctx);
        return;
      }
      if (any) {
        for (int i = 0; i < 5; i++) pend_[i] = b[i];
        has_pend_ = true;
        pend_at_ = now;
      }
      return;
  }
}

void Reader::raw(const uint8_t b[5], uint32_t now, Emit emit, void* ctx) {
  bool sym = down(b, 0, 2), alt = down(b, 0, 4);
  bool shift = down(b, 1, 6) || down(b, 2, 3);
  for (int c = 0; c < 5; c++) {
    uint8_t pressed = b[c] & ~prev_[c];
    for (int r = 0; r < 7; r++) {
      if (!((pressed >> r) & 1)) continue;
      if (c == 3 && r == 3) { emit(ENTER, ctx); act_c_ = -1; continue; }
      if (c == 4 && r == 3) { emit(BACKSPACE, ctx); act_c_ = 4; act_r_ = 3; act_ch_ = BACKSPACE; act_at_ = now; rep_at_ = now + REPEAT_DELAY_MS; continue; }
      char k = KEYS[c][r];
      if (!k) continue;                  // a modifier
      if (alt) {                         // Alt+B is the keyboard's own backlight toggle
        if (k == 'c') emit(COPY, ctx);
        else if (k == 'v') emit(PASTE, ctx);
        act_c_ = -1;
        continue;
      }
      char s = sym ? SYMS[c][r] : 0;
      char ch = s ? s : k;
      if (!s && shift && ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
      emit((uint8_t)ch, ctx);
      act_c_ = (int8_t)c; act_r_ = (int8_t)r; act_ch_ = (uint8_t)ch; act_at_ = now; long_done_ = false;
    }
  }
  if (act_c_ >= 0 && !down(b, act_c_, act_r_)) act_c_ = -1;   // released
  if (act_c_ >= 0) {
    if (act_ch_ == BACKSPACE) {
      while ((int32_t)(now - rep_at_) >= 0) { emit(BACKSPACE, ctx); rep_at_ += REPEAT_MS; }
    } else if (!long_done_ && now - act_at_ >= LONG_MS) {
      long_done_ = true;
      emit(LONG | act_ch_, ctx);
    }
  }
  for (int i = 0; i < 5; i++) prev_[i] = b[i];
}
}  // namespace kbd
