// HTTP body reader: lengths, chunks cut anywhere, silence, trickle, close and size bound.
#include "core/http_body.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <string>

struct Fake {
  std::string data;
  size_t step = 1000, pos = 0;
  bool closes = false;    // closed once everything is read, else silent
  uint32_t ms = 0, tick = 0;   // tick: ms each read takes
  int read(uint8_t* b, size_t n) {
    ms += tick;
    size_t k = data.size() - pos;
    if (!k) return closes ? -1 : 0;
    if (k > step) k = step;
    if (k > n) k = n;
    memcpy(b, data.data() + pos, k);
    pos += k;
    return (int)k;
  }
  uint32_t now() { return ms; }
  void idle() { ms += 5; }
};

static int get(Fake io, std::string& out, long length, bool chunked, size_t max = 100000) {
  out.clear();
  return http_body::read(io, out, length, chunked, 1000, 5000, max);
}

int main() {
  using namespace http_body;
  std::string out, body(3000, 'x');
  Fake io;

  io.data = body + "next answer";   // never read past the length
  assert(get(io, out, 3000, false) == OK && out == body);
  io.data = body.substr(0, 10);     // silent after a part: not forever, and not OK
  assert(get(io, out, 3000, false) == TIMEOUT);
  io.closes = true;
  assert(get(io, out, 3000, false) == LOST);
  assert(get(io, out, -1, false) == OK && out.size() == 10);   // ends with the connection
  io.closes = false;
  io.step = 1;
  io.tick = 500;                    // one byte per 500 ms: the total deadline stops it
  assert(get(io, out, 3000, false) == TIMEOUT);
  io.tick = 0;

  io.data = "5\r\nhello\r\n6;ext=1\r\n world\r\n0\r\nX-Trailer: 1\r\n\r\n";
  for (size_t step : {(size_t)1, (size_t)3, (size_t)1000}) {
    io.step = step;
    assert(get(io, out, -1, true) == OK && out == "hello world");
  }
  io.data = "5\r\nhel";
  assert(get(io, out, -1, true) == TIMEOUT);
  io.data = "zz\r\n";
  assert(get(io, out, -1, true) == LOST);

  io.data = body;
  assert(get(io, out, 3000, false, 100) == TOO_LARGE);
  assert(get(io, out, -1, false, 100) == TOO_LARGE);
  io.data = "ffffffff\r\n" + body;
  assert(get(io, out, -1, true, 100) == TOO_LARGE);
  assert(get(io, out, 0, false) == OK && out.empty());
  puts("http_body ok");
}
