#include "ota_manifest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

namespace otam {

// ---- a strict reader for one flat JSON object (strings, numbers, true/false/null) ----
namespace {
struct Reader {
  const char* p;
  const char* end;
  void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
  bool eat(char c) { ws(); if (p < end && *p == c) { p++; return true; } return false; }

  static void utf8(std::string& o, uint32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
  }
  bool hex4(uint32_t& v) {
    if (end - p < 4) return false;
    v = 0;
    for (int i = 0; i < 4; i++, p++) {
      char c = *p;
      int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (d < 0) return false;
      v = v * 16 + d;
    }
    return true;
  }
  bool str(std::string& o) {
    if (!eat('"')) return false;
    o.clear();
    while (p < end) {
      unsigned char c = *p++;
      if (c == '"') return true;
      if (c < 0x20) return false;
      if (c != '\\') { o += (char)c; continue; }
      if (p >= end) return false;
      char e = *p++;
      switch (e) {
        case '"': case '\\': case '/': o += e; break;
        case 'n': o += '\n'; break;
        case 't': o += '\t'; break;
        case 'r': o += '\r'; break;
        case 'b': o += '\b'; break;
        case 'f': o += '\f'; break;
        case 'u': {
          uint32_t c1;
          if (!hex4(c1)) return false;
          if (c1 >= 0xD800 && c1 < 0xDC00) {   // surrogate pair
            uint32_t c2;
            if (end - p < 2 || p[0] != '\\' || p[1] != 'u') return false;
            p += 2;
            if (!hex4(c2) || c2 < 0xDC00 || c2 >= 0xE000) return false;
            c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
          } else if (c1 >= 0xDC00 && c1 < 0xE000) {
            return false;
          }
          utf8(o, c1);
          break;
        }
        default: return false;
      }
    }
    return false;
  }
  // Scalars other than strings, kept as their text ("123", "true", "null").
  bool scalar(std::string& o) {
    ws();
    const char* s = p;
    while (p < end && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z'))) p++;
    o.assign(s, p - s);
    return !o.empty();
  }
};

bool unhex(const std::string& s, uint8_t* out, size_t n) {
  if (s.size() != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    unsigned v;
    if (!isxdigit((unsigned char)s[2 * i]) || !isxdigit((unsigned char)s[2 * i + 1])) return false;
    sscanf(s.c_str() + 2 * i, "%2x", &v);
    out[i] = (uint8_t)v;
  }
  return true;
}

bool to_u64(const std::string& s, uint64_t& v) {
  if (s.empty() || s.size() > 15) return false;
  v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  return true;
}

std::string hex(const uint8_t* b, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
  return s;
}
}  // namespace

Err parse(const char* json, size_t len, const char* channel, Manifest& m) {
  m = Manifest();
  Reader r{json, json + len};
  if (!r.eat('{')) return Err::Json;
  enum { F_FORMAT = 1, F_DEVICE = 2, F_CHANNEL = 4, F_VERSION = 8, F_BUILD = 16, F_URL = 32, F_SIZE = 64,
         F_SHA = 128, F_SIG = 256, F_NOTES = 512 };
  const int need = 1023;
  int seen = 0;
  std::string key, sval;
  bool first = true;
  for (;;) {
    if (r.eat('}')) break;
    if (!first && !r.eat(',')) return Err::Json;
    first = false;
    if (!r.str(key) || !r.eat(':')) return Err::Json;
    r.ws();
    if (r.p >= r.end) return Err::Json;
    bool is_str = *r.p == '"';
    if (is_str ? !r.str(sval) : !r.scalar(sval)) return Err::Json;   // objects and arrays end here too
    uint64_t n = 0;
    bool num = !is_str && to_u64(sval, n);
    if (key == "format") { if (!num || n != FORMAT) return Err::Format; seen |= F_FORMAT; }
    else if (key == "device") { if (!is_str) return Err::Format; m.device = sval; seen |= F_DEVICE; }
    else if (key == "channel") { if (!is_str) return Err::Format; m.channel = sval; seen |= F_CHANNEL; }
    else if (key == "version") { if (!is_str || sval.size() > 24) return Err::Format; m.version = sval; seen |= F_VERSION; }
    else if (key == "build") { if (!num) return Err::Format; m.build = n; seen |= F_BUILD; }
    else if (key == "url") { if (!is_str || sval.size() > 200) return Err::Format; m.url = sval; seen |= F_URL; }
    else if (key == "size") { if (!num || n == 0 || n > 0xFFFFFFFFu) return Err::Format; m.size = (uint32_t)n; seen |= F_SIZE; }
    else if (key == "sha256") { if (!is_str || !unhex(sval, m.sha256, 32)) return Err::Format; seen |= F_SHA; }
    else if (key == "signature") { if (!is_str || !unhex(sval, m.sig, 64)) return Err::Format; seen |= F_SIG; }
    else if (key == "notes") { if (!is_str || sval.size() > NOTES_MAX) return Err::Format; m.notes = sval; seen |= F_NOTES; }
    else if (key == "min_battery") { if (!num || n > 100) return Err::Format; m.min_battery = (uint8_t)(n < MIN_BATTERY ? MIN_BATTERY : n); }
    else if (key == "git") { if (is_str && sval.size() <= 40) m.git = sval; }
    else if (key == "date") { if (is_str && sval.size() <= 32) m.date = sval; }
    // other keys: ignored, so the format can grow without breaking older devices
  }
  r.ws();
  if (r.p != r.end) return Err::Json;
  if ((seen & need) != need) return Err::Missing;
  if (m.device != DEVICE) return Err::Device;
  if (m.channel != channel) return Err::Channel;
  if (version_code(m.version.c_str()) != m.build || m.build == 0) return Err::Build;
  return Err::Ok;
}

std::string signed_message(const Manifest& m) {
  char num[64];
  std::string s = "bemeshlink-firmware/1\n";
  s += "device=" + m.device + "\n";
  s += "channel=" + m.channel + "\n";
  s += "version=" + m.version + "\n";
  snprintf(num, sizeof num, "build=%llu\nsize=%lu\n", (unsigned long long)m.build, (unsigned long)m.size);
  s += num;
  s += "sha256=" + hex(m.sha256, 32) + "\n";
  snprintf(num, sizeof num, "min_battery=%u\n", (unsigned)m.min_battery);
  s += num;
  s += "notes=" + m.notes;
  return s;
}

uint64_t version_code(const char* v) {
  if (!v) return 0;
  unsigned long part[3];
  const char* p = v;
  for (int i = 0; i < 3; i++) {
    if (*p < '0' || *p > '9') return 0;
    char* e;
    part[i] = strtoul(p, &e, 10);
    if (part[i] >= 1000 || e - p > 3) return 0;
    p = e;
    if (i < 2 && *p++ != '.') return 0;
  }
  unsigned long pre = 99;
  if (*p == '-') {   // "-beta.4", "-rc.1"
    p++;
    const char* tag = p;
    while ((*p >= 'a' && *p <= 'z')) p++;
    if (p == tag || *p++ != '.' || *p < '0' || *p > '9') return 0;
    char* e;
    pre = strtoul(p, &e, 10);
    if (pre < 1 || pre > 98 || e - p > 2) return 0;
    p = e;
  }
  if (*p) return 0;
  return ((uint64_t)(part[0] * 1000 + part[1]) * 1000 + part[2]) * 100 + pre;
}

std::string resolve_url(const char* base, const char* url) {
  std::string u = url ? url : "";
  if (u.empty()) return "";
  auto web = [](const std::string& s) { return s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0; };
  if (web(u)) return u;
  if (u.find("://") != std::string::npos || u.find("..") != std::string::npos) return "";
  std::string b = base ? base : "";
  if (!web(b)) return "";
  if (u[0] == '/') {   // origin-relative
    size_t host = b.find("://") + 3;
    size_t slash = b.find('/', host);
    return (slash == std::string::npos ? b : b.substr(0, slash)) + u;
  }
  size_t q = b.find_first_of("?#");
  if (q != std::string::npos) b = b.substr(0, q);
  return b.substr(0, b.rfind('/') + 1) + u;
}

std::string fmt_size(uint32_t bytes) {
  char buf[24];
  if (bytes < 1024 * 1024) {
    snprintf(buf, sizeof buf, "%lu Ko", (unsigned long)((bytes + 1023) / 1024));
  } else {
    unsigned long tenths = (unsigned long)(((uint64_t)bytes * 10 + 512 * 1024) / (1024 * 1024));
    snprintf(buf, sizeof buf, "%lu,%lu Mo", tenths / 10, tenths % 10);
  }
  return buf;
}

std::string fmt_ago(uint32_t s) {
  char buf[32];
  if (s < 60) return "à l’instant";
  if (s < 3600) snprintf(buf, sizeof buf, "il y a %lu min", (unsigned long)(s / 60));
  else if (s < 86400) snprintf(buf, sizeof buf, "il y a %lu h", (unsigned long)(s / 3600));
  else snprintf(buf, sizeof buf, "il y a %lu j", (unsigned long)(s / 86400));
  return buf;
}

std::string fmt_eta(uint32_t done, uint32_t total, uint32_t elapsed_ms) {
  if (done < 64 * 1024 || elapsed_ms < 1500 || done >= total) return "";
  uint64_t left_ms = (uint64_t)(total - done) * elapsed_ms / done;
  uint32_t s = (uint32_t)((left_ms + 999) / 1000);
  char buf[32];
  if (s < 60) snprintf(buf, sizeof buf, "environ %lu s", (unsigned long)(s < 5 ? 5 : (s + 4) / 5 * 5));
  else snprintf(buf, sizeof buf, "environ %lu min", (unsigned long)((s + 30) / 60));
  return buf;
}

std::string fmt_date(const std::string& iso) {
  static const char* const months[] = {"janv.", "févr.", "mars", "avr.", "mai", "juin",
                                       "juil.", "août", "sept.", "oct.", "nov.", "déc."};
  int y, mo, d;
  if (iso.size() < 10 || sscanf(iso.c_str(), "%4d-%2d-%2d", &y, &mo, &d) != 3 || mo < 1 || mo > 12 || d < 1 || d > 31)
    return "";
  return std::to_string(d) + " " + months[mo - 1];
}
}  // namespace otam
