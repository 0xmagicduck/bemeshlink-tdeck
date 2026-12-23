// Reads an HTTP response body with an idle and a total deadline: HTTPClient::writeToStream() waits forever on
// a connection that goes silent, and then every later request waits behind it. Also bounds the size.
// Plain C++ so tests/test_http_body.cpp covers it.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string>

namespace http_body {

// Failures carry HTTPClient's HTTPC_ERROR_* values.
enum { OK = 0, LOST = -5, TOO_LARGE = -8, TIMEOUT = -11 };

// io: int read(uint8_t*, size_t) = bytes read, 0 none yet, -1 closed; uint32_t now() in ms; void idle().
// length: Content-Length, -1 when unknown (then the body ends with the connection, unless chunked).
template <class IO>
int read(IO& io, std::string& out, long length, bool chunked, uint32_t idle_ms, uint32_t total_ms, size_t max) {
  enum { SIZE, DATA, DATA_END, TRAILER } st = chunked ? SIZE : DATA;
  long left = chunked ? 0 : length;   // of the body or of the chunk; -1 = until the connection closes
  if (!chunked) {
    if (length == 0) return OK;
    if (length > 0 && (size_t)length > max) return TOO_LARGE;
    if (length > 0) out.reserve(length);
  }
  std::string line;
  uint8_t buf[1024];
  uint32_t start = io.now(), last = start;
  for (;;) {
    if (io.now() - start > total_ms) return TIMEOUT;
    size_t want = st == DATA && left >= 0 && (size_t)left < sizeof buf && !chunked ? (size_t)left : sizeof buf;
    int n = io.read(buf, want);
    if (n < 0) return !chunked && length < 0 ? OK : LOST;
    if (n == 0) {
      if (io.now() - last > idle_ms) return TIMEOUT;
      io.idle();
      continue;
    }
    last = io.now();
    for (int i = 0; i < n;) {
      if (st == DATA) {
        size_t k = n - i;
        if (left >= 0 && k > (size_t)left) k = left;
        if (out.size() + k > max) return TOO_LARGE;
        out.append((const char*)buf + i, k);
        i += k;
        if (left >= 0 && !(left -= k)) {
          if (!chunked) return OK;
          st = DATA_END;
        }
        continue;
      }
      char c = (char)buf[i++];
      if (c != '\n') {
        if (c != '\r' && line.size() < 32) line += c;
        continue;
      }
      if (st == SIZE) {   // "1a2f" or "1a2f;extension"
        char* end;
        left = strtol(line.c_str(), &end, 16);
        if (end == line.c_str() || left < 0) return LOST;
        st = left ? DATA : TRAILER;
      } else if (st == DATA_END) {
        st = SIZE;
      } else if (line.empty()) {
        return OK;
      }
      line.clear();
    }
  }
}
}  // namespace http_body
