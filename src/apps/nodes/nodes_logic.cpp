#include "nodes_logic.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace nodes {

void fmt_ago(uint32_t now, uint32_t t, char* out, size_t n) {
  if (!t || now < 1700000000u || t > now + 300) { snprintf(out, n, "%s", ""); return; }
  uint32_t d = now > t ? now - t : 0;
  if (d < 60) snprintf(out, n, "à l’instant");
  else if (d < 3600) snprintf(out, n, "il y a %u min", (unsigned)(d / 60));
  else if (d < 86400) snprintf(out, n, "il y a %u h", (unsigned)(d / 3600));
  else if (d < 2 * 86400) snprintf(out, n, "hier");
  else if (d < 60 * 86400) snprintf(out, n, "il y a %u j", (unsigned)(d / 86400));
  else snprintf(out, n, "il y a %u mois", (unsigned)(d / (30 * 86400)));
}

void fmt_duration(uint32_t s, char* out, size_t n) {
  if (s < 60) snprintf(out, n, "%u s", (unsigned)s);
  else if (s < 3600) snprintf(out, n, "%u min", (unsigned)(s / 60));
  else if (s < 86400) snprintf(out, n, "%u h %u min", (unsigned)(s / 3600), (unsigned)(s % 3600 / 60));
  else snprintf(out, n, "%u j %u h", (unsigned)(s / 86400), (unsigned)(s % 86400 / 3600));
}

void fmt_distance(double m, char* out, size_t n) {
  if (m < 1000) snprintf(out, n, "%d m", (int)(m / 10 + 0.5) * 10);
  else if (m < 9950) {
    int d = (int)(m / 100 + 0.5);   // tenths of km
    snprintf(out, n, "%d,%d km", d / 10, d % 10);
  } else snprintf(out, n, "%d km", (int)(m / 1000 + 0.5));
}

const char* path_label(int8_t p, char* buf, size_t n) {
  if (p < 0) return "Diffusion";
  if (p == 0) return "Direct";
  snprintf(buf, n, "%d saut%s", p, p > 1 ? "s" : "");
  return buf;
}

void initials(const char* name, char* out, size_t n) {
  size_t o = 0;
  int letters = 0;
  bool word_start = true;
  for (const char* p = name; *p && letters < 2; ) {
    unsigned char c = (unsigned char)*p;
    int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    bool alnum = c >= 0x80 || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z');
    if (alnum && word_start) {
      if (o + len + 1 > n) break;
      for (int i = 0; i < len && p[i]; i++) out[o++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : p[i];
      letters++;
      word_start = false;
    } else if (!alnum) {
      word_start = true;
    }
    for (int i = 0; i < len && *p; i++) p++;
  }
  if (!o && n > 1) out[o++] = '?';
  if (n) out[o < n ? o : n - 1] = 0;
}

void to_hex(const uint8_t* b, int len, char* out) {
  static const char* H = "0123456789abcdef";
  for (int i = 0; i < len; i++) { out[2 * i] = H[b[i] >> 4]; out[2 * i + 1] = H[b[i] & 15]; }
  out[2 * len] = 0;
}

static int hexval(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c |= 0x20;
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool from_hex(const char* s, uint8_t* out, int len) {
  if ((int)strlen(s) != 2 * len) return false;
  for (int i = 0; i < len; i++) {
    int h = hexval(s[2 * i]), l = hexval(s[2 * i + 1]);
    if (h < 0 || l < 0) return false;
    out[i] = (uint8_t)(h << 4 | l);
  }
  return true;
}

void fingerprint(const uint8_t key[32], char* out, size_t n) {
  char h[17];
  to_hex(key, 8, h);
  snprintf(out, n, "%.4s %.4s %.4s %.4s", h, h + 4, h + 8, h + 12);
}

const char* type_label(uint8_t t) {
  switch (t) {
    case mesh_api::TYPE_REPEATER: return "Répéteur";
    case mesh_api::TYPE_ROOM: return "Salon";
    case mesh_api::TYPE_SENSOR: return "Capteur";
    default: return "Contact";
  }
}

static double rad(double d) { return d * M_PI / 180.0; }

double distance_m(double lat1, double lon1, double lat2, double lon2) {
  double dlat = rad(lat2 - lat1), dlon = rad(lon2 - lon1);
  double a = sin(dlat / 2) * sin(dlat / 2) + cos(rad(lat1)) * cos(rad(lat2)) * sin(dlon / 2) * sin(dlon / 2);
  return 6371000.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

double bearing_deg(double lat1, double lon1, double lat2, double lon2) {
  double y = sin(rad(lon2 - lon1)) * cos(rad(lat2));
  double x = cos(rad(lat1)) * sin(rad(lat2)) - sin(rad(lat1)) * cos(rad(lat2)) * cos(rad(lon2 - lon1));
  double b = atan2(y, x) * 180.0 / M_PI;
  return b < 0 ? b + 360 : b;
}

static int octant(double deg) { return ((int)floor((fmod(deg, 360) + 360 + 22.5) / 45)) % 8; }
const char* cardinal(double deg) {
  static const char* C[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
  return C[octant(deg)];
}
const char* cardinal_long(double deg) {
  static const char* C[] = {"nord", "nord-est", "est", "sud-est", "sud", "sud-ouest", "ouest", "nord-ouest"};
  return C[octant(deg)];
}

// Lower-cases ASCII and folds the common Latin-1 accents (UTF-8 C3 xx) to their base letter.
static int fold(const char* s, char* out, int cap) {
  int o = 0;
  for (const unsigned char* p = (const unsigned char*)s; *p && o < cap - 1; p++) {
    unsigned char c = *p;
    if (c == 0xC3 && p[1]) {
      unsigned char d = p[1] | 0x20;   // upper -> lower in the C3 block
      char b = 0;
      if (d >= 0xA0 && d <= 0xA5) b = 'a';
      else if (d == 0xA7) b = 'c';
      else if (d >= 0xA8 && d <= 0xAB) b = 'e';
      else if (d >= 0xAC && d <= 0xAF) b = 'i';
      else if (d == 0xB1) b = 'n';
      else if ((d >= 0xB2 && d <= 0xB6) || d == 0xB8) b = 'o';
      else if (d >= 0xB9 && d <= 0xBC) b = 'u';
      else if (d == 0xBD || d == 0xBF) b = 'y';
      if (b) { out[o++] = b; p++; continue; }
    }
    out[o++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
  }
  out[o] = 0;
  return o;
}

bool matches(const mesh_api::Contact& c, const char* q) {
  if (!q || !*q) return true;
  char fq[40], fn[64];
  fold(q, fq, sizeof fq);
  fold(c.name, fn, sizeof fn);
  if (strstr(fn, fq)) return true;
  int ql = strlen(fq);
  if (ql < 2 || ql > 16) return false;
  char kh[33];
  to_hex(c.pub_key, 16, kh);
  return strncmp(kh, fq, ql) == 0;
}

// Sort context for qsort (single UI task, so a static is fine).
static const mesh_api::Contact* s_all;
static Sort s_sort;
static Origin s_me;
static float* s_dist;

static int cmp_name(const mesh_api::Contact& a, const mesh_api::Contact& b) {
  char fa[64], fb[64];
  fold(a.name, fa, sizeof fa);
  fold(b.name, fb, sizeof fb);
  return strcmp(fa, fb);
}

static int cmp(const void* pa, const void* pb) {
  uint16_t ia = *(const uint16_t*)pa, ib = *(const uint16_t*)pb;
  const mesh_api::Contact &a = s_all[ia], &b = s_all[ib];
  if (s_sort == S_DISTANCE && s_dist) {
    float da = s_dist[ia], db = s_dist[ib];   // < 0 = unknown, last
    if ((da < 0) != (db < 0)) return da < 0 ? 1 : -1;
    if (da >= 0 && da != db) return da < db ? -1 : 1;
  }
  if (s_sort == S_NAME) {
    int r = cmp_name(a, b);
    if (r) return r;
  }
  if (a.last_heard != b.last_heard) return a.last_heard > b.last_heard ? -1 : 1;
  return ia < ib ? -1 : 1;
}

int select(const mesh_api::Contact* all, int n, Filter f, const char* q, Sort s, const Origin& me, uint16_t* out) {
  bool searching = q && *q;
  int m = 0;
  for (int i = 0; i < n; i++) {
    const mesh_api::Contact& c = all[i];
    if (searching) {
      if (!matches(c, q)) continue;
    } else {
      if (f == F_FAV && !c.favourite) continue;
      if (f == F_REPEATER && c.type != mesh_api::TYPE_REPEATER) continue;
      if (f == F_ROOM && c.type != mesh_api::TYPE_ROOM) continue;
      if (f == F_SENSOR && c.type != mesh_api::TYPE_SENSOR) continue;
    }
    out[m++] = (uint16_t)i;
  }
  s_all = all; s_sort = s; s_me = me; s_dist = nullptr;
  if (s == S_DISTANCE && me.valid) {
    s_dist = (float*)malloc(sizeof(float) * (n ? n : 1));
    if (s_dist)
      for (int k = 0; k < m; k++) {
        const mesh_api::Contact& c = all[out[k]];
        s_dist[out[k]] = has_pos(c) ? (float)distance_m(me.lat, me.lon, c.lat_e6 / 1e6, c.lon_e6 / 1e6) : -1.f;
      }
  }
  qsort(out, m, sizeof out[0], cmp);
  free(s_dist);
  s_dist = nullptr;
  return m;
}

int contact_uri(const char* name, const uint8_t key[32], uint8_t type, char* out, size_t n) {
  char enc[100];
  size_t o = 0;
  static const char* H = "0123456789ABCDEF";
  for (const unsigned char* p = (const unsigned char*)name; *p && o + 4 < sizeof enc; p++) {
    unsigned char c = *p;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
      enc[o++] = c;
    else if (c == ' ') enc[o++] = '+';
    else { enc[o++] = '%'; enc[o++] = H[c >> 4]; enc[o++] = H[c & 15]; }
  }
  enc[o] = 0;
  char hex[65];
  to_hex(key, 32, hex);
  int r = snprintf(out, n, "meshcore://contact/add?name=%s&public_key=%s&type=%u", enc, hex, type ? type : 1);
  return r < 0 || (size_t)r >= n ? -1 : r;
}

static uint16_t u16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool parse_status(const uint8_t* d, int len, RemoteStatus& s) {
  memset(&s, 0, sizeof s);
  if (!d || len < 48) return false;
  s.batt_mv = u16(d + 0);
  s.tx_queue = u16(d + 2);
  s.noise_floor = (int16_t)u16(d + 4);
  s.last_rssi = (int16_t)u16(d + 6);
  s.n_recv = u32(d + 8);
  s.n_sent = u32(d + 12);
  s.air_secs = u32(d + 16);
  s.uptime_secs = u32(d + 20);
  s.sent_flood = u32(d + 24);
  s.sent_direct = u32(d + 28);
  s.recv_flood = u32(d + 32);
  s.recv_direct = u32(d + 36);
  s.err_events = u16(d + 40);
  s.last_snr = (int16_t)u16(d + 42) / 4.0f;
  s.direct_dups = u16(d + 44);
  s.flood_dups = u16(d + 46);
  if (len >= 56) {
    s.repeater_ext = true;
    s.rx_air_secs = u32(d + 48);
    s.recv_errors = u32(d + 52);
  } else if (len >= 52) {
    s.room_ext = true;
    s.posted = u16(d + 48);
    s.post_push = u16(d + 50);
  }
  return true;
}

int trace_size_code(int hash_bytes) { return hash_bytes >= 2 ? 1 : 0; }

int trace_path(const uint8_t* path, int hops, int hb, const uint8_t dest[32], bool include_dest, uint8_t* out, int cap) {
  if (hops < 0 || hb < 1 || hb > 3) return 0;
  int e = 1 << trace_size_code(hb);
  // Out and back; without the destination the last repeater turns the trace around.
  int back = include_dest ? hops : hops - 1;
  int entries = hops + (include_dest ? 1 : 0) + (back > 0 ? back : 0);
  if (entries == 0) return 0;
  if (entries > TRACE_MAX || entries * e > cap) return -1;
  int o = 0;
  for (int i = 0; i < hops; i++, o += e) memcpy(out + o, path + i * hb, e);
  if (include_dest) { memcpy(out + o, dest, e); o += e; }
  for (int i = back - 1; i >= 0; i--, o += e) memcpy(out + o, path + i * hb, e);
  return o;
}

bool parse_trace(const uint8_t* raw, int len, uint32_t tag, float final_snr, TraceResult& r) {
  if (!raw || len < 2) return false;
  uint8_t h = raw[0];
  int route = h & 3, ptype = (h >> 2) & 15;
  if (ptype != 9 || (route != 2 && route != 3)) return false;   // TRACE, direct
  int i = 1 + (route == 3 ? 4 : 0);
  if (i >= len) return false;
  int snr_count = raw[i++];            // trace packets append one raw SNR byte per hop
  if (snr_count >= 64 || i + snr_count + 9 > len) return false;
  const uint8_t* snrs = raw + i;
  i += snr_count;
  if (u32(raw + i) != tag) return false;
  uint8_t flags = raw[i + 8];
  i += 9;
  if ((flags & 3) > 1) return false;   // we only send 1- and 2-byte entries; larger ones would overrun hashes[]
  int e = 1 << (flags & 3);
  int hash_len = len - i;
  if (hash_len <= 0 || hash_len % e || hash_len / e > TRACE_MAX) return false;
  if ((snr_count << (flags & 3)) < hash_len) return false;   // not back with us yet
  r.hops = hash_len / e;
  r.hash_bytes = e;
  memcpy(r.hashes, raw + i, hash_len < (int)sizeof r.hashes ? hash_len : sizeof r.hashes);
  for (int k = 0; k < r.hops; k++) r.snr[k] = (int8_t)snrs[k] / 4.0f;
  r.snr[r.hops] = final_snr;
  return true;
}

// ---------------------------------------------------------------- telemetry
namespace {
struct LppType { uint8_t type, size; bool sign; float div; const char* label; const char* unit; int places; };
const LppType LPP[] = {
    {0, 1, false, 1, "Entrée", "", 0},          {1, 1, false, 1, "Sortie", "", 0},
    {2, 2, true, 100, "Analogique", "", 2},     {3, 2, true, 100, "Sortie analogique", "", 2},
    {100, 4, false, 1, "Valeur", "", 0},        {101, 2, false, 1, "Luminosité", "lux", 0},
    {102, 1, false, 1, "Présence", "", 0},      {103, 2, true, 10, "Température", "°C", 1},
    {104, 1, false, 2, "Humidité", "%", 0},     {115, 2, false, 10, "Pression", "hPa", 1},
    {116, 2, false, 100, "Tension", "V", 2},    {117, 2, true, 1000, "Courant", "A", 3},
    {118, 4, false, 1, "Fréquence", "Hz", 0},   {120, 1, false, 1, "Pourcentage", "%", 0},
    {121, 2, true, 1, "Altitude", "m", 0},      {125, 2, false, 1, "Concentration", "ppm", 0},
    {128, 2, false, 1, "Puissance", "W", 0},    {130, 4, false, 1000, "Distance", "m", 3},
    {131, 4, false, 1000, "Énergie", "kWh", 3}, {132, 2, false, 1, "Direction", "°", 0},
    {133, 4, false, 1, "Horodatage", "", 0},    {LPP_GPS_TYPE, 9, true, 10000, "Position", "", 5},
    {142, 1, false, 1, "Interrupteur", "", 0},
};
const LppType* lpp_type(uint8_t t) {
  for (const LppType& e : LPP) if (e.type == t) return &e;
  return nullptr;
}
float be_value(const uint8_t* p, int n, bool sign, float div) {
  int64_t v = 0;
  for (int i = 0; i < n; i++) v = (v << 8) | p[i];
  if (sign && (p[0] & 0x80)) v -= (int64_t)1 << (8 * n);
  return (float)v / div;
}
}  // namespace

int parse_lpp(const uint8_t* d, int len, Reading* out, int cap) {
  int n = 0, o = 0;
  while (n < cap && o + 2 < len && d[o]) {   // channel 0 = padding
    const LppType* t = lpp_type(d[o + 1]);
    if (!t || o + 2 + t->size > len) break;
    Reading& r = out[n++];
    r = Reading{d[o], t->type, {0, 0, 0}};
    const uint8_t* p = d + o + 2;
    if (t->type == LPP_GPS_TYPE) {
      r.v[0] = be_value(p, 3, true, 10000);
      r.v[1] = be_value(p + 3, 3, true, 10000);
      r.v[2] = be_value(p + 6, 3, true, 100);
    } else {
      r.v[0] = be_value(p, t->size, t->sign, t->div);
    }
    o += 2 + t->size;
  }
  return n;
}

void format_reading(const Reading& r, char* label, size_t ln, char* value, size_t vn) {
  const LppType* t = lpp_type(r.type);
  if (!t) { snprintf(label, ln, "Capteur %u", r.channel); snprintf(value, vn, "?"); return; }
  // channel 1 is the node itself: its voltage is the battery
  if (r.channel == 1 && r.type == 116) snprintf(label, ln, "Batterie");
  else if (r.channel == 1) snprintf(label, ln, "%s", t->label);
  else snprintf(label, ln, "%s (canal %u)", t->label, r.channel);
  if (r.type == LPP_GPS_TYPE) snprintf(value, vn, "%.5f, %.5f", r.v[0], r.v[1]);
  else {
    snprintf(value, vn, "%.*f%s%s", t->places, r.v[0], *t->unit ? " " : "", t->unit);
    for (char* p = value; *p; p++) if (*p == '.') *p = ',';
  }
}

}  // namespace nodes
