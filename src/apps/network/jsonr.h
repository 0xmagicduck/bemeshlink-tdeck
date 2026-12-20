// Tiny zero-copy JSON reader: walks a response body in place, no allocation, no DOM. Enough for
// the bemeshlink.app API on a device with little internal RAM; also builds in the simulator and tests.
// A value is a [p, e) span of the buffer; an empty span means "missing" (or malformed input).
#pragma once
#include <stddef.h>

namespace jr {

struct V {
  const char* p = nullptr;
  const char* e = nullptr;
  explicit operator bool() const { return p != nullptr; }
};

V parse(const char* s, size_t n);          // the whole document (must be one complete value)
V get(V obj, const char* key);             // object member
V path(V v, const char* dotted);           // nested members: "data.items"
// Iterates an array (or an object's values): start with an empty cur.
bool next(V arr, V& cur);
// Iterates an object's members: start with an empty val.
bool next_member(V obj, V& key, V& val);
bool is_null(V v);
double num(V v, double def);               // def when missing, null or not a number
long integer(V v, long def);
// Decoded UTF-8 into out (always terminated, cut on a character boundary). False if not a string.
bool str(V v, char* out, size_t n);
bool str_eq(V v, const char* s);           // raw comparison of a string without escapes
}  // namespace jr
