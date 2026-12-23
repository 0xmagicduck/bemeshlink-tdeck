#include "map_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mapcore {

// ------------------------------------------------------------------ Web Mercator
static double world(int z) { return (double)TILE * (double)(1u << z); }
double lon_to_x(double lon, int z) { return (lon + 180.0) / 360.0 * world(z); }
double lat_to_y(double lat, int z) {
  if (lat > 85.0511) lat = 85.0511;
  if (lat < -85.0511) lat = -85.0511;
  double s = lat * M_PI / 180.0;
  return (1.0 - asinh(tan(s)) / M_PI) / 2.0 * world(z);
}
double x_to_lon(double x, int z) { return x / world(z) * 360.0 - 180.0; }
double y_to_lat(double y, int z) { return atan(sinh(M_PI * (1.0 - 2.0 * y / world(z)))) * 180.0 / M_PI; }
double meters_per_pixel(double lat, int z) { return 156543.03392 * cos(lat * M_PI / 180.0) / (double)(1u << z); }

double distance_m(double lat1, double lon1, double lat2, double lon2) {
  double p1 = lat1 * M_PI / 180, p2 = lat2 * M_PI / 180, dp = p2 - p1, dl = (lon2 - lon1) * M_PI / 180;
  double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
  return 6371000.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

int scale_bar(double lat, int z, int max_px, char* label, size_t n) {
  static const double steps[] = {1, 2, 5};
  double mpp = meters_per_pixel(lat, z), max_m = mpp * max_px, best = 1;
  for (double p = 1; p <= 1e7; p *= 10)
    for (double k : steps)
      if (k * p <= max_m) best = k * p;
  if (best >= 1000) snprintf(label, n, "%g km", best / 1000);
  else snprintf(label, n, "%g m", best);
  return (int)lround(best / mpp);
}

// ------------------------------------------------------------------ bundles
static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

void bundle_path(char* out, size_t n, int z, uint32_t bx, uint32_t by) {
  snprintf(out, n, "/maps/%s/%d/%u/%u.bmt", STYLE, z, (unsigned)bx, (unsigned)by);
}

bool bundle_head_ok(const uint8_t* h, int z, uint32_t bx, uint32_t by) {
  return memcmp(h, "BMT1", 4) == 0 && h[4] == z && h[5] == BUNDLE_SHIFT && (h[6] | h[7] << 8) == TILE &&
         rd32(h + 8) == bx && rd32(h + 12) == by;
}

bool bundle_entry(const uint8_t* header, int i, uint32_t file_size, uint32_t& off, uint32_t& len) {
  off = rd32(header + 16 + 8 * i);
  len = rd32(header + 20 + 8 * i);
  if (len == 0) return true;
  return off >= (uint32_t)BUNDLE_HEADER && off <= file_size && len <= file_size - off;
}

bool qoi_complete(const uint8_t* data, size_t len) {
  static const uint8_t end[8] = {0, 0, 0, 0, 0, 0, 0, 1};
  return len >= 14 + 8 && memcmp(data + len - 8, end, 8) == 0;
}

bool bundle_valid(const uint8_t* data, size_t len, int z, uint32_t bx, uint32_t by) {
  if (len < (size_t)BUNDLE_HEADER || !bundle_head_ok(data, z, bx, by)) return false;
  for (int i = 0; i < BUNDLE_SIDE * BUNDLE_SIDE; i++) {
    uint32_t off, n;
    if (!bundle_entry(data, i, len, off, n)) return false;
    if (n && !qoi_complete(data + off, n)) return false;
  }
  return true;
}

Range bundles_in(double west, double south, double east, double north, int z) {
  uint32_t last = (1u << z) - 1;
  auto clampx = [&](double v) { return v < 0 ? 0u : v > last ? last : (uint32_t)v; };
  uint32_t x0 = clampx(lon_to_x(west, z) / TILE), x1 = clampx(lon_to_x(east, z) / TILE);
  uint32_t y0 = clampx(lat_to_y(north, z) / TILE), y1 = clampx(lat_to_y(south, z) / TILE);
  return {x0 >> BUNDLE_SHIFT, x1 >> BUNDLE_SHIFT, y0 >> BUNDLE_SHIFT, y1 >> BUNDLE_SHIFT};
}

// ------------------------------------------------------------------ QOI
static inline uint32_t pack(uint8_t r, uint8_t g, uint8_t b, uint8_t a) { return r | g << 8 | b << 16 | (uint32_t)a << 24; }
static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) { return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; }

bool qoi_begin(Qoi& q, const uint8_t* data, uint32_t len) {
  memset(&q, 0, sizeof q);
  if (len < 14 + 8 || memcmp(data, "qoif", 4) != 0) return false;
  q.w = (uint32_t)data[4] << 24 | data[5] << 16 | data[6] << 8 | data[7];
  q.h = (uint32_t)data[8] << 24 | data[9] << 16 | data[10] << 8 | data[11];
  if (q.w == 0 || q.h == 0 || q.w > 4096 || q.h > 4096 || (data[12] != 3 && data[12] != 4)) return false;
  q.data = data;
  q.len = len;
  q.pos = 14;
  q.a = 255;
  return true;
}

QoiStatus qoi_decode(Qoi& q, uint16_t* out, uint32_t max_pixels) {
  const uint32_t total = q.w * q.h, end = q.len - 8;   // the stream ends with 8 padding bytes
  uint32_t stop = q.done + max_pixels > total ? total : q.done + max_pixels;
  const uint8_t* d = q.data;
  uint16_t px = rgb565(q.r, q.g, q.b);
  while (q.done < stop) {
    if (q.run) {
      q.run--;
      out[q.done++] = px;
      continue;
    }
    if (q.pos >= end) return QoiStatus::Error;
    uint8_t op = d[q.pos++];
    if (op == 0xFE) {
      if (q.pos + 3 > end) return QoiStatus::Error;
      q.r = d[q.pos]; q.g = d[q.pos + 1]; q.b = d[q.pos + 2];
      q.pos += 3;
    } else if (op == 0xFF) {
      if (q.pos + 4 > end) return QoiStatus::Error;
      q.r = d[q.pos]; q.g = d[q.pos + 1]; q.b = d[q.pos + 2]; q.a = d[q.pos + 3];
      q.pos += 4;
    } else if ((op >> 6) == 0) {
      uint32_t c = q.index[op];
      q.r = c; q.g = c >> 8; q.b = c >> 16; q.a = c >> 24;
    } else if ((op >> 6) == 1) {
      q.r += ((op >> 4) & 3) - 2;
      q.g += ((op >> 2) & 3) - 2;
      q.b += (op & 3) - 2;
    } else if ((op >> 6) == 2) {
      if (q.pos >= end) return QoiStatus::Error;
      int dg = (op & 63) - 32;
      uint8_t nb = d[q.pos++];
      q.r += dg - 8 + (nb >> 4);
      q.g += dg;
      q.b += dg - 8 + (nb & 15);
    } else {
      q.run = op & 63;   // this pixel plus run more
    }
    q.index[(q.r * 3 + q.g * 5 + q.b * 7 + q.a * 11) % 64] = pack(q.r, q.g, q.b, q.a);
    px = rgb565(q.r, q.g, q.b);
    out[q.done++] = px;
  }
  return q.done == total ? QoiStatus::Done : QoiStatus::More;
}

// ------------------------------------------------------------------ trail CSV
int parse_trail(const char* csv, size_t len, TrailPoint* out, int max) { return trail_append(out, 0, max, csv, len, nullptr); }

int trail_append(TrailPoint* out, int n, int max, const char* csv, size_t len, size_t* used) {
  if (used) *used = 0;
  if (max <= 0) return 0;
  if (n > max) n = max;
  int count = n, head = n % max, added = 0;   // ring of the last max points; out[head] is the oldest when full
  const char* p = csv;
  const char* end = csv + len;
  char line[96];
  while (p < end) {
    const char* nl = (const char*)memchr(p, '\n', end - p);
    if (!nl) break;   // torn: the writer always ends a row with its newline
    size_t k = nl - p;
    if (k >= sizeof line) k = sizeof line - 1;   // extra columns past best_snr are not read
    memcpy(line, p, k);
    line[k] = 0;
    double ts, lat, lon, snr = 0;
    int heard = 0;
    int got = sscanf(line, "%lf,%lf,%lf,%d,%lf", &ts, &lat, &lon, &heard, &snr);
    if (got >= 4 && ts >= 0 && ts < 4294967296.0 && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 &&
        !(lat == 0 && lon == 0)) {
      TrailPoint& t = out[head];
      t.ts = (uint32_t)ts;
      t.lat = lat;
      t.lon = lon;
      t.heard = heard > 0 ? (heard > 65535 ? 65535 : heard) : 0;
      t.snr = got == 5 && snr == snr ? (int8_t)(snr < -127 ? -127 : snr > 127 ? 127 : lround(snr)) : NO_SNR;
      head = (head + 1) % max;
      if (count < max) count++;
      added++;
    }
    p = nl + 1;
    if (used) *used = p - csv;
  }
  if (count == max && head) {   // rotate so the points stay in time order
    TrailPoint* tmp = (TrailPoint*)malloc(sizeof(TrailPoint) * max);
    if (tmp) {
      for (int i = 0; i < max; i++) tmp[i] = out[(head + i) % max];
      memcpy(out, tmp, sizeof(TrailPoint) * max);
      free(tmp);
    }
  }
  // only the new points: distance_m() is double trigonometry, too slow to redo for the whole trail per ping
  for (int i = count - (added < count ? added : count); i < count; i++) {
    const TrailPoint& a = out[i ? i - 1 : 0];
    TrailPoint& b = out[i];
    uint32_t dt = b.ts > a.ts ? b.ts - a.ts : a.ts - b.ts;
    b.joined = i && dt <= TRAIL_JOIN_S && distance_m(a.lat, a.lon, b.lat, b.lon) <= TRAIL_JOIN_M;
  }
  if (count) out[0].joined = 0;   // its predecessor was dropped: no line from nowhere
  return count;
}

int trail_level(const TrailPoint& t) {
  if (!t.heard) return 0;
  if (t.snr == NO_SNR) return 2;
  return t.snr >= 5 ? 3 : t.snr >= -5 ? 2 : 1;
}

int fit_zoom(uint32_t w22, uint32_t h22, int vw, int vh, int maxz) {
  int z = maxz;
  while (z > MIN_Z && ((w22 >> (22 - z)) > (uint32_t)vw || (h22 >> (22 - z)) > (uint32_t)vh)) z--;
  return z;
}

// ------------------------------------------------------------------ minimal JSON reader
namespace {
struct J {
  const char* p;
  const char* e;
  void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
  bool eat(char c) { ws(); if (p < e && *p == c) { p++; return true; } return false; }
  bool peek(char c) { ws(); return p < e && *p == c; }

  // String into out (UTF-8, truncated to fit on a character boundary); out may be null to skip.
  bool str(char* out, size_t n) {
    if (!eat('"')) return false;
    size_t k = 0;
    bool full = !out || n == 0;
    auto put = [&](const char* b, int m) {
      if (!full && k + m < n) { memcpy(out + k, b, m); k += m; }
      else full = true;   // never split a character: stop writing, keep scanning
    };
    while (p < e && *p != '"') {
      if (*p == '\\' && p + 1 < e) {
        char c = p[1];
        p += 2;
        if (c == 'u' && p + 4 <= e) {
          char hex[5] = {p[0], p[1], p[2], p[3], 0};
          uint32_t u = (uint32_t)strtoul(hex, nullptr, 16);
          p += 4;
          char b[3];
          if (u < 0x80) { b[0] = u; put(b, 1); }
          else if (u < 0x800) { b[0] = 0xC0 | u >> 6; b[1] = 0x80 | (u & 63); put(b, 2); }
          else { b[0] = 0xE0 | u >> 12; b[1] = 0x80 | ((u >> 6) & 63); b[2] = 0x80 | (u & 63); put(b, 3); }
        } else {
          char b = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
          put(&b, 1);
        }
      } else {
        unsigned char c = *p;
        int m = c < 0xC0 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        if (p + m > e) m = e - p;
        put(p, m);
        p += m;
      }
    }
    if (out && n) out[k] = 0;
    return eat('"');
  }
  bool num(double& v) {
    ws();
    char* end;
    v = strtod(p, &end);
    if (end == p) return false;
    p = end;
    return true;
  }
  bool null() { ws(); if (e - p >= 4 && memcmp(p, "null", 4) == 0) { p += 4; return true; } return false; }
  bool skip(int depth = 0) {
    ws();
    if (p >= e || depth > 32) return false;
    if (*p == '"') return str(nullptr, 0);
    if (*p == '{' || *p == '[') {
      char close = *p == '{' ? '}' : ']';
      bool obj = *p == '{';
      p++;
      if (eat(close)) return true;
      for (;;) {
        if (obj) { if (!str(nullptr, 0) || !eat(':')) return false; }
        if (!skip(depth + 1)) return false;
        if (eat(',')) continue;
        return eat(close);
      }
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']') p++;   // number, true, false, null
    return true;
  }
  // Object iteration: begin with '{' consumed by obj(); member() reads "key": and leaves the value.
  bool obj() { return eat('{'); }
  bool member(char* key, size_t n, bool& first) {
    if (eat('}')) return false;
    if (!first && !eat(',')) return false;
    first = false;
    return str(key, n) && eat(':');
  }
  bool arr() { return eat('['); }
  bool elem(bool& first) {
    if (eat(']')) return false;
    if (!first && !eat(',')) return false;
    first = false;
    return true;
  }
};

uint8_t hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0; }
}  // namespace

static bool parse_node(J& j, Node& n) {
  memset(&n, 0, sizeof n);
  bool has_lat = false, has_lon = false, first = true;
  char key[16], val[72];
  if (!j.obj()) return false;
  while (j.member(key, sizeof key, first)) {
    double v;
    if (!strcmp(key, "lat") || !strcmp(key, "lon")) {
      if (j.null()) continue;
      if (!j.num(v)) return false;
      if (key[1] == 'a') { n.lat = v; has_lat = true; } else { n.lon = v; has_lon = true; }
    } else if (!strcmp(key, "name")) {
      if (j.null()) continue;
      if (!j.str(n.name, sizeof n.name)) return false;
    } else if (!strcmp(key, "pk") || !strcmp(key, "status") || !strcmp(key, "type")) {
      if (j.null()) continue;
      if (!j.str(val, sizeof val)) return false;
      if (key[0] == 'p') {
        for (int i = 0; i < 32 && val[2 * i] && val[2 * i + 1]; i++) n.key[i] = hexval(val[2 * i]) << 4 | hexval(val[2 * i + 1]);
      } else if (key[0] == 's') {
        n.status = !strcmp(val, "up") ? NS_UP : !strcmp(val, "uncertain") ? NS_UNCERTAIN
                 : (!strcmp(val, "down") || !strcmp(val, "likely-down")) ? NS_DOWN : NS_IDLE;
      } else {
        n.room = strstr(val, "room") != nullptr;
      }
    } else if (!j.skip()) {
      return false;
    }
  }
  // network data: a NaN or out-of-range position would poison the Mercator maths
  return has_lat && has_lon && n.lat >= -90 && n.lat <= 90 && n.lon >= -180 && n.lon <= 180 && !(n.lat == 0 && n.lon == 0);
}

int parse_nodes(const char* json, size_t len, Node* out, int max, int& next_offset) {
  J j{json, json + len};
  next_offset = -1;
  int added = 0;
  char key[24];
  bool first = true, complete = false;
  // a cut body or a captive portal's page must not pass for an empty list
  if (J{json, json + len}.skip() == false || !j.obj()) return -1;
  while (j.member(key, sizeof key, first)) {
    if (strcmp(key, "data") != 0) { if (!j.skip()) return -1; continue; }
    bool f2 = true;
    if (!j.obj()) return -1;
    while (j.member(key, sizeof key, f2)) {
      if (!strcmp(key, "items")) {
        bool f3 = true;
        if (!j.arr()) return -1;
        while (j.elem(f3)) {
          Node n;
          if (parse_node(j, n) && added < max) out[added++] = n;   // no position: skipped
        }
        complete = true;
      } else if (!strcmp(key, "next_offset")) {
        double v;
        if (j.null()) next_offset = -1;
        else if (j.num(v)) next_offset = (int)v;
        else return -1;
      } else if (!j.skip()) {
        return -1;
      }
    }
  }
  return complete ? added : -1;
}

int parse_manifest(const char* json, size_t len, Region* out, int max) {
  J j{json, json + len};
  int count = 0;
  char key[24];
  bool first = true;
  if (!j.obj()) return 0;
  while (j.member(key, sizeof key, first)) {
    if (strcmp(key, "regions") != 0) { if (!j.skip()) return count; continue; }
    bool f2 = true;
    if (!j.arr()) return count;
    while (j.elem(f2)) {
      Region r;
      memset(&r, 0, sizeof r);
      bool f3 = true;
      if (!j.obj()) return count;
      while (j.member(key, sizeof key, f3)) {
        double v;
        if (!strcmp(key, "id")) { if (!j.str(r.id, sizeof r.id)) return count; }
        else if (!strcmp(key, "name")) { if (!j.str(r.name, sizeof r.name)) return count; }
        else if (!strcmp(key, "minzoom") || !strcmp(key, "maxzoom")) {
          if (!j.num(v)) return count;
          uint8_t z = v < 0 ? 0 : v > MAX_Z ? MAX_Z : (uint8_t)v;
          if (key[1] == 'i') r.minz = z; else r.maxz = z;
        } else if (!strcmp(key, "bbox")) {
          bool f4 = true;
          float* dst[4] = {&r.west, &r.south, &r.east, &r.north};
          int k = 0;
          if (!j.arr()) return count;
          while (j.elem(f4)) { if (!j.num(v)) return count; if (k < 4) *dst[k++] = v; }
        } else if (!strcmp(key, "zooms")) {
          bool f4 = true;
          char zk[8];
          if (!j.obj()) return count;
          while (j.member(zk, sizeof zk, f4)) {
            int z = atoi(zk);
            bool f5 = true;
            char fk[12];
            if (!j.obj()) return count;
            while (j.member(fk, sizeof fk, f5)) {
              if (!j.num(v)) return count;
              if (z < 0 || z > MAX_Z) continue;
              if (!strcmp(fk, "bundles")) r.zoom[z].bundles = (uint32_t)v;
              else if (!strcmp(fk, "bytes")) r.zoom[z].kbytes = (uint32_t)(v / 1024 + 0.5);
            }
          }
        } else if (!j.skip()) {
          return count;
        }
      }
      bool box_ok = r.west >= -180 && r.east <= 180 && r.west < r.east && r.south >= -85 && r.north <= 85 && r.south < r.north;
      if (r.id[0] && box_ok && r.minz >= MIN_Z && r.minz <= r.maxz && count < max) out[count++] = r;
    }
  }
  return count;
}
}  // namespace mapcore
