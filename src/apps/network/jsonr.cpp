#include "jsonr.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace jr {

static const char* ws(const char* p, const char* e) {
  while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
  return p;
}

// End of the value starting at p (no leading whitespace), or nullptr if malformed or truncated.
static const char* skip(const char* p, const char* e) {
  if (p >= e) return nullptr;
  if (*p == '"') {
    for (p++; p < e; p++) {
      if (*p == '\\') p++;
      else if (*p == '"') return p + 1;
    }
    return nullptr;
  }
  if (*p == '{' || *p == '[') {
    int depth = 0;
    for (; p < e; p++) {
      if (*p == '"') {
        const char* q = skip(p, e);
        if (!q) return nullptr;
        p = q - 1;
      } else if (*p == '{' || *p == '[') {
        depth++;
      } else if (*p == '}' || *p == ']') {
        if (--depth == 0) return p + 1;
      }
    }
    return nullptr;
  }
  const char* s = p;
  while (p < e && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
  return p > s ? p : nullptr;
}

static V value_at(const char* p, const char* e) {
  V v;
  p = ws(p, e);
  const char* end = skip(p, e);
  if (end) { v.p = p; v.e = end; }
  return v;
}

V parse(const char* s, size_t n) { return s ? value_at(s, s + n) : V(); }

// Moves to the element after cur (or the first one); container is '[' or '{'.
static bool step(V c, const char*& p) {
  p = ws(p, c.e);
  if (p >= c.e) return false;
  if (*p == ',') p = ws(p + 1, c.e);
  return p < c.e && *p != ']' && *p != '}';
}

bool next_member(V obj, V& key, V& val) {
  if (!obj || *obj.p != '{') return false;
  const char* p = val ? val.e : obj.p + 1;
  if (!step(obj, p) || *p != '"') return false;
  key = value_at(p, obj.e);
  if (!key) return false;
  p = ws(key.e, obj.e);
  if (p >= obj.e || *p != ':') return false;
  val = value_at(p + 1, obj.e);
  return (bool)val;
}

bool next(V arr, V& cur) {
  if (!arr) return false;
  if (*arr.p == '{') {
    V k;
    return next_member(arr, k, cur);
  }
  if (*arr.p != '[') return false;
  const char* p = cur ? cur.e : arr.p + 1;
  if (!step(arr, p)) return false;
  cur = value_at(p, arr.e);
  return (bool)cur;
}

bool str_eq(V v, const char* s) {
  size_t n = strlen(s);
  return v && *v.p == '"' && (size_t)(v.e - v.p) == n + 2 && memcmp(v.p + 1, s, n) == 0;
}

V get(V obj, const char* key) {
  V k, val;
  while (next_member(obj, k, val))
    if (str_eq(k, key)) return val;
  return V();
}

V path(V v, const char* dotted) {
  char part[48];
  while (v && *dotted) {
    const char* dot = strchr(dotted, '.');
    size_t n = dot ? (size_t)(dot - dotted) : strlen(dotted);
    if (n >= sizeof part) return V();
    memcpy(part, dotted, n);
    part[n] = 0;
    v = get(v, part);
    dotted += n + (dot ? 1 : 0);
  }
  return v;
}

bool is_null(V v) { return v && v.e - v.p == 4 && memcmp(v.p, "null", 4) == 0; }

double num(V v, double def) {
  if (!v || !(*v.p == '-' || (*v.p >= '0' && *v.p <= '9'))) return def;
  char buf[40];
  size_t n = v.e - v.p;
  if (n >= sizeof buf) return def;
  memcpy(buf, v.p, n);
  buf[n] = 0;
  char* end;
  double d = strtod(buf, &end);
  return end == buf + n && isfinite(d) ? d : def;
}

long integer(V v, long def) {
  double d = num(v, NAN);
  // out-of-range double -> long is undefined: clamp what the network sends
  return isnan(d) ? def : d >= 2147483647.0 ? 2147483647L : d <= -2147483648.0 ? -2147483647L - 1 : (long)d;
}

static int hex4(const char* p) {
  int x = 0;
  for (int i = 0; i < 4; i++) {
    char c = p[i];
    x <<= 4;
    if (c >= '0' && c <= '9') x |= c - '0';
    else if (c >= 'a' && c <= 'f') x |= c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') x |= c - 'A' + 10;
    else return -1;
  }
  return x;
}

bool str(V v, char* out, size_t n) {
  if (!n) return false;
  out[0] = 0;
  if (!v || *v.p != '"') return false;
  size_t o = 0;
  const char* e = v.e - 1;
  for (const char* p = v.p + 1; p < e; p++) {
    char enc[4];
    int len = 1;
    unsigned cp = 0;
    if (*p != '\\') {
      enc[0] = *p;
    } else if (++p < e) {
      switch (*p) {
        case 'n': enc[0] = '\n'; break;
        case 't': enc[0] = '\t'; break;
        case 'r': enc[0] = '\r'; break;
        case 'b': enc[0] = '\b'; break;
        case 'f': enc[0] = '\f'; break;
        case 'u': {
          if (e - p < 5 || (cp = hex4(p + 1)) > 0xFFFF) { len = 0; break; }
          p += 4;
          if (cp >= 0xD800 && cp < 0xDC00 && e - p >= 7 && p[1] == '\\' && p[2] == 'u') {
            int lo = hex4(p + 3);
            if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
          }
          if (cp < 0x80) { enc[0] = (char)cp; }
          else if (cp < 0x800) { enc[0] = (char)(0xC0 | cp >> 6); enc[1] = (char)(0x80 | (cp & 63)); len = 2; }
          else if (cp < 0x10000) { enc[0] = (char)(0xE0 | cp >> 12); enc[1] = (char)(0x80 | ((cp >> 6) & 63)); enc[2] = (char)(0x80 | (cp & 63)); len = 3; }
          else { enc[0] = (char)(0xF0 | cp >> 18); enc[1] = (char)(0x80 | ((cp >> 12) & 63)); enc[2] = (char)(0x80 | ((cp >> 6) & 63)); enc[3] = (char)(0x80 | (cp & 63)); len = 4; }
          break;
        }
        default: enc[0] = *p;   // \" \\ \/
      }
    } else {
      break;
    }
    if (o + len >= n) break;
    memcpy(out + o, enc, len);
    o += len;
  }
  // never leave half a UTF-8 character at the end
  size_t k = o;
  while (k > 0 && ((unsigned char)out[k - 1] & 0xC0) == 0x80) k--;
  if (k > 0 && ((unsigned char)out[k - 1] & 0x80)) {
    unsigned char lead = out[k - 1];
    size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
    if (o - (k - 1) < need) o = k - 1;
  }
  out[o] = 0;
  return true;
}
}  // namespace jr
