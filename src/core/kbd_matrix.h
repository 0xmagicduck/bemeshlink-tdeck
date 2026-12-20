// T-Deck keyboard (ESP32-C3 at I2C 0x55) decoding, plain C++ (tests/test_kbd_matrix.cpp).
//
// The keyboard firmware has two modes. Key mode (the default) sends one character per press and
// nothing while a key is held. Raw mode (command 0x03, firmware from June 2025) sends the matrix:
// 5 bytes, one per column, bit r set while the key at row r is down. Raw mode gives long presses
// (accents), backspace repeat and Alt shortcuts. Both look the same when idle (all zero), so the
// first keystroke decides: a raw press stays in the following reads, a key-mode character is there
// once. Older keyboards never leave key mode and keep working as before.
#pragma once
#include <stdint.h>

namespace kbd {

// Codes handed to the key queue: LVGL key codes (LV_KEY_ENTER 10, LV_KEY_BACKSPACE 8), characters,
// or one of these.
constexpr uint32_t ENTER = 10, BACKSPACE = 8;
constexpr uint32_t LONG = 0x40000000;     // | character: held long enough for its variants
constexpr uint32_t COPY = 0x20000001;     // Alt+C
constexpr uint32_t PASTE = 0x20000002;    // Alt+V

constexpr uint32_t LONG_MS = 420, REPEAT_DELAY_MS = 450, REPEAT_MS = 60;

typedef void (*Emit)(uint32_t code, void* ctx);

class Reader {
 public:
  enum class Mode : uint8_t { Unknown, Raw, Key };
  // One read of 5 bytes (raw mode was requested; a keyboard without it still answers in key mode).
  void feed(const uint8_t b[5], uint32_t now_ms, Emit emit, void* ctx);
  Mode mode() const { return mode_; }

 private:
  void raw(const uint8_t b[5], uint32_t now, Emit emit, void* ctx);
  Mode mode_ = Mode::Unknown;
  uint8_t pend_[5] = {};
  bool has_pend_ = false;
  uint32_t pend_at_ = 0;
  uint8_t prev_[5] = {};
  int8_t act_c_ = -1, act_r_ = -1;   // last printable key pressed, while held
  uint32_t act_ch_ = 0, act_at_ = 0, rep_at_ = 0;
  bool long_done_ = false;
};

// Key-mode byte to a code (0 = nothing).
uint32_t key_mode_code(uint8_t c);
}  // namespace kbd
