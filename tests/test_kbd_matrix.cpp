// Host tests for the keyboard decoder: mode detection, layout, long press, repeat, shortcuts.
// SOURCES: src/core/kbd_matrix.cpp
#include <assert.h>
#include <stdio.h>
#include <vector>
#include "core/kbd_matrix.h"

using namespace kbd;

static std::vector<uint32_t> got;
static void emit(uint32_t k, void*) { got.push_back(k); }

static void feed(Reader& r, uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3, uint8_t c4, uint32_t t) {
  uint8_t b[5] = {c0, c1, c2, c3, c4};
  r.feed(b, t, emit, nullptr);
}

int main() {
  {  // raw keyboard: Q held decides raw; a long hold offers variants once
    Reader r;
    feed(r, 0, 0, 0, 0, 0, 0);
    feed(r, 0x01, 0, 0, 0, 0, 10);   // q down
    assert(got.empty() && r.mode() == Reader::Mode::Unknown);
    feed(r, 0x01, 0, 0, 0, 0, 25);
    assert(r.mode() == Reader::Mode::Raw && got.size() == 1 && got[0] == 'q');
    feed(r, 0x01, 0, 0, 0, 0, 500);
    feed(r, 0x01, 0, 0, 0, 0, 900);
    assert(got.size() == 2 && got[1] == (LONG | 'q'));
    feed(r, 0, 0, 0, 0, 0, 950);
    // shift + e = E; sym + q = #; enter
    got.clear();
    feed(r, 0, 0x40 | 0x01, 0, 0, 0, 1000);   // left shift (1,6) with e (1,0)
    feed(r, 0, 0, 0, 0, 0, 1010);
    feed(r, 0x04 | 0x01, 0, 0, 0, 0, 1020);    // sym (0,2) with q
    feed(r, 0, 0, 0, 0, 0, 1030);
    feed(r, 0, 0, 0, 0x08, 0, 1040);           // enter (3,3)
    feed(r, 0, 0, 0, 0, 0, 1050);
    assert(got.size() == 3 && got[0] == 'E' && got[1] == '#' && got[2] == ENTER);
    // alt + c, alt + v
    got.clear();
    feed(r, 0x10, 0, 0x20, 0, 0, 1100);   // alt (0,4), c (2,5)
    feed(r, 0x10, 0, 0, 0, 0, 1110);
    feed(r, 0x10, 0, 0x10, 0, 0, 1120);   // v (2,4)
    feed(r, 0, 0, 0, 0, 0, 1130);
    assert(got.size() == 2 && got[0] == COPY && got[1] == PASTE);
    // backspace repeats while held
    got.clear();
    feed(r, 0, 0, 0, 0, 0x08, 2000);
    feed(r, 0, 0, 0, 0, 0x08, 2300);
    assert(got.size() == 1);
    feed(r, 0, 0, 0, 0, 0x08, 2000 + REPEAT_DELAY_MS + REPEAT_MS * 2);
    assert(got.size() == 4);
    feed(r, 0, 0, 0, 0, 0, 3000);
    feed(r, 0, 0, 0, 0, 0, 4000);
    assert(got.size() == 4);
  }
  {  // a first press outside column 0 can only be raw
    got.clear();
    Reader r;
    feed(r, 0, 0, 0x04, 0, 0, 0);   // t (2,2)
    assert(r.mode() == Reader::Mode::Raw && got.size() == 1 && got[0] == 't');
  }
  {  // key-mode keyboard: the character is there once, then zero
    got.clear();
    Reader r;
    feed(r, 'a', 0, 0, 0, 0, 0);
    feed(r, 0, 0, 0, 0, 0, 15);
    assert(r.mode() == Reader::Mode::Key && got.size() == 1 && got[0] == 'a');
    feed(r, 0x0D, 0, 0, 0, 0, 30);
    feed(r, 'b', 0, 0, 0, 0, 45);
    assert(got.size() == 3 && got[1] == ENTER && got[2] == 'b');
  }
  printf("kbd matrix ok\n");
  return 0;
}
