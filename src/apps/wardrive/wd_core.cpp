#include "wd_core.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace wd {

double metres(double lat1, double lon1, double lat2, double lon2) {
  const double r = M_PI / 180;
  double x = (lon2 - lon1) * r * cos((lat1 + lat2) / 2 * r), y = (lat2 - lat1) * r;
  return 6371000.0 * sqrt(x * x + y * y);
}

static void hex(const uint8_t* b, int n, char* out, bool upper) {
  const char* d = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  for (int i = 0; i < n; i++) { out[2 * i] = d[b[i] >> 4]; out[2 * i + 1] = d[b[i] & 15]; }
  out[2 * n] = 0;
}

bool parse_packet(const uint8_t* raw, int len, Pkt& p) {
  if (!raw || len < 2) return false;
  p.route = raw[0] & 3;
  p.type = (raw[0] >> 2) & 15;
  int i = (p.route == ROUTE_TFLOOD || p.route == ROUTE_TDIRECT) ? 5 : 1;
  if (len <= i) return false;
  uint8_t plb = raw[i++];
  p.hops = plb & 63;
  p.hash_size = p.type == PT_TRACE ? 1 : (plb >> 6) + 1;
  if (p.hash_size == 4 || len < i + p.hops * p.hash_size) return false;
  p.path = raw + i;
  p.payload = raw + i + p.hops * p.hash_size;
  p.payload_len = len - (i + p.hops * p.hash_size);
  return true;
}

void hop_hex(const Pkt& p, int k, char* out) { hex(p.path + k * p.hash_size, p.hash_size, out, false); }

bool direct_hop(const Pkt& p, char* out) {
  if ((p.route == ROUTE_TFLOOD || p.route == ROUTE_FLOOD) && p.hops && p.type != PT_TRACE) {
    hop_hex(p, p.hops - 1, out);
    return true;
  }
  // advert payload: key (32), timestamp (4), signature (64), app data flags (low 4 bits: 2 = repeater)
  if (p.type == PT_ADVERT && !p.hops && p.payload_len > 100 && (p.payload[100] & 15) == 2) {
    hex(p.payload, 4, out, false);
    return true;
  }
  return false;
}

void disc_request(uint32_t tag, uint8_t o[DISC_REQ_LEN]) {
  o[0] = 0x80;          // NODE_DISCOVER_REQ, full keys (bit 0 clear)
  o[1] = 1 << 2;        // filter: ADV_TYPE_REPEATER
  memcpy(o + 2, &tag, 4);
  memset(o + 6, 0, 4);  // since = 0: every repeater answers
}

bool parse_disc_answer(const uint8_t* b, int len, DiscAnswer& a) {
  if (len < 6 + 32 || (b[0] & 0xF0) != 0x90 || (b[0] & 0x0F) != 2) return false;
  a.remote_snr = (int8_t)b[1] / 4.0f;
  memcpy(&a.tag, b + 2, 4);
  memcpy(a.pub_key, b + 6, 32);
  return true;
}

void heard_add_echo(Heard* list, int& n, const char* id, bool direct, float snr) {
  for (int i = 0; i < n; i++) {
    Heard& h = list[i];
    if (h.disc || strcmp(h.id, id)) continue;
    if (direct && (!h.has_snr || snr > h.snr)) { h.has_snr = true; h.snr = snr; }
    return;
  }
  if (n >= MAX_HEARD) return;
  Heard& h = list[n++];
  memset(&h, 0, sizeof h);
  snprintf(h.id, sizeof h.id, "%s", id);
  h.has_snr = direct;
  h.snr = direct ? snr : 0;
}

bool same_id(const char* a, const char* b) {
  size_t la = strlen(a), lb = strlen(b), n = la < lb ? la : lb;
  return n && !strncmp(a, b, n);
}

bool id_of_key(const char* id, const uint8_t* key, int key_len) {
  int n = (int)strlen(id) / 2;
  if (n > key_len) n = key_len;
  if (n <= 0 || n > 4) return false;
  char k[9];
  hex(key, n, k, false);
  return same_id(id, k);
}

bool same_heard(const Heard& a, const Heard& b) {
  if (a.disc && b.disc) return !memcmp(a.key, b.key, 32);
  if (a.disc) return id_of_key(b.id, a.key, 32);
  if (b.disc) return id_of_key(a.id, b.key, 32);
  return same_id(a.id, b.id);
}

bool heard_add_disc(Heard* list, int& n, const DiscAnswer& a, float local_snr, int16_t rssi) {
  for (int i = 0; i < n; i++) if (list[i].disc && !memcmp(list[i].key, a.pub_key, 32)) return false;
  if (n >= MAX_HEARD) return false;
  Heard& h = list[n++];
  memset(&h, 0, sizeof h);
  hex(a.pub_key, 1, h.id, false);
  h.disc = true;
  memcpy(h.key, a.pub_key, 32);
  h.has_snr = true;
  h.snr = local_snr;
  h.remote_snr = a.remote_snr;
  h.rssi = rssi;
  return true;
}

static void upper(const char* in, char out[9]) {
  int i = 0;
  for (; i < 8 && in[i]; i++) out[i] = (char)toupper((unsigned char)in[i]);
  out[i] = 0;
}

// ---- encoder ----
struct Out {
  char* p; int max, len; bool ok;
  void add(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
};
void Out::add(const char* fmt, ...) {
  if (!ok) return;
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(p + len, max - len, fmt, ap);
  va_end(ap);
  if (n < 0 || n >= max - len) { ok = false; return; }
  len += n;
}

int heard_text(const Heard* h, int n, char* out, int max) {
  Out o{out, max, 0, max > 0};
  int k = 0;
  for (int i = 0; i < n; i++) {
    if (h[i].disc) continue;
    char up[9];
    upper(h[i].id, up);
    if (h[i].has_snr) o.add("%s%s(%.2f)", k ? "," : "", up, h[i].snr);
    else o.add("%s%s(null)", k ? "," : "", up);
    k++;
  }
  if (!k) o.add("None");
  return o.ok ? o.len : -1;
}

static void head(Out& o, const char* type, const Where& w, const Origin& g) {
  o.add("{\"type\":\"%s\",\"lat\":%.6f,\"lon\":%.6f,\"timestamp\":%u", type, w.lat, w.lon, (unsigned)w.ts);
  if (w.has_alt) o.add(",\"altitude\":%d,\"altitude_ref\":\"msl\"", (int)lroundf(w.alt_m));
  o.add(",\"contact\":\"%s\",\"power\":\"%.3fw\",\"radio_freq\":\"%.3f\",\"client\":\"bemeshlink-tdeck\"",
        g.contact, pow(10.0, g.tx_dbm / 10.0) / 1000.0, g.freq_mhz);
}

int encode_tx(const Where& w, const Origin& g, const Heard* h, int n, char* out, int max) {
  char heard[MAX_HEARD * 20 + 8];
  if (heard_text(h, n, heard, sizeof heard) < 0) return -1;
  Out o{out, max, 0, max > 0};
  head(o, "TX", w, g);
  o.add(",\"heard_repeats\":\"%s\"}", heard);
  return o.ok ? o.len : -1;
}

int encode_rx(const Where& w, const Origin& g, const char* id, float snr, char* out, int max) {
  char up[9];
  upper(id, up);
  Out o{out, max, 0, max > 0};
  head(o, "RX", w, g);
  o.add(",\"heard_repeats\":\"%s(%.2f)\"}", up, snr);
  return o.ok ? o.len : -1;
}

int encode_disc(const Where& w, const Origin& g, const Heard* a, char* out, int max) {
  Out o{out, max, 0, max > 0};
  head(o, "DISC", w, g);
  if (!a) {
    o.add(",\"repeater_id\":null}");
  } else {
    char key[65], id[3];
    hex(a->key, 32, key, false);
    hex(a->key, 1, id, true);
    o.add(",\"repeater_id\":\"%s\",\"public_key\":\"%s\",\"local_snr\":%.2f,\"remote_snr\":%.2f", id, key, a->snr, a->remote_snr);
    if (a->rssi) o.add(",\"local_rssi\":%d", a->rssi);
    o.add("}");
  }
  return o.ok ? o.len : -1;
}

int batch_body(const char* lines, int len, char* out, int max, int* items) {
  Out o{out, max, 0, max > 0};
  o.add("{\"data\":[");
  int n = 0;
  for (int i = 0; i < len;) {
    const char* nl = (const char*)memchr(lines + i, '\n', len - i);
    int end = nl ? (int)(nl - lines) : len;
    if (end > i && lines[i] == '{') {   // skips blank or torn lines (power cut mid-append)
      if (lines[end - 1] == '}') {
        o.add("%s%.*s", n ? "," : "", end - i, lines + i);
        n++;
      }
    }
    i = end + 1;
  }
  o.add("]}");
  if (items) *items = n;
  return o.ok ? o.len : -1;
}

static long field(const char* body, const char* name) {
  const char* p = strstr(body, name);
  if (!p) return 0;
  p += strlen(name);
  while (*p == ' ' || *p == ':') p++;
  return strtol(p, nullptr, 10);
}

int parse_upload_reply(const char* body) {
  if (!body || !strstr(body, "\"success\"")) return -1;
  const char* s = strstr(body, "\"success\"") + 9;
  while (*s == ' ' || *s == ':') s++;
  if (strncmp(s, "true", 4)) return -1;
  return (int)(field(body, "\"accepted\"") + field(body, "\"duplicates\""));
}

// ---- scheduler ----
bool in_privacy_zone(const SchedConfig& c, double lat, double lon) {
  return c.privacy_m && c.has_home && metres(c.home_lat, c.home_lon, lat, lon) < c.privacy_m;
}

Covered::~Covered() { free(pts); }

bool Covered::init(int capacity) {
  free(pts);
  pts = (int32_t(*)[2])calloc(capacity, sizeof *pts);
  cap = pts ? capacity : 0;
  clear();
  return pts != nullptr;
}

void Covered::add(double lat, double lon) {
  if (!cap) return;
  pts[head][0] = (int32_t)lround(lat * 1e6);
  pts[head][1] = (int32_t)lround(lon * 1e6);
  head = (head + 1) % cap;
  if (n < cap) n++;
}

bool Covered::near(double lat, double lon, double r_m) const {
  int32_t la = (int32_t)lround(lat * 1e6), lo = (int32_t)lround(lon * 1e6);
  float ky = 0.111195f, kx = ky * (float)cos(lat * M_PI / 180), r2 = (float)(r_m * r_m);   // metres per 1e-6 degree
  int32_t span = (int32_t)(r_m / ky) + 1;
  for (int i = 0; i < n; i++) {
    int32_t dy = pts[i][0] - la;
    if (dy > span || dy < -span) continue;
    float y = dy * ky, x = (pts[i][1] - lo) * kx;
    if (x * x + y * y <= r2) return true;
  }
  return false;
}

Verdict decide(const SchedConfig& c, const SchedState& s, bool fix_ok, double lat, double lon, uint32_t now_s,
               const Covered* cov) {
  Verdict v{Decision::NoFix, 0, 0};
  if (!fix_ok) return v;
  if (in_privacy_zone(c, lat, lon)) { v.d = Decision::Privacy; return v; }
  auto due = [&]() { v.d = cov && cov->near(lat, lon, c.dist_m / 2.0) ? Decision::Covered : Decision::Ping; return v; };
  if (!s.pinged) return due();
  uint32_t since = now_s - s.at_s;
  if (since < c.min_gap_s) { v.d = Decision::Cooldown; v.wait_s = c.min_gap_s - since; return v; }
  uint32_t timed = s.skipped_s > s.at_s ? now_s - s.skipped_s : since;
  double moved = metres(s.lat, s.lon, lat, lon);
  if (moved >= c.dist_m) return due();
  if (c.every_s && timed >= c.every_s && moved >= TIMED_MIN_MOVE_M) return due();
  v.d = Decision::Move;
  v.left_m = (uint32_t)lround(c.dist_m - moved);
  v.wait_s = c.every_s && timed < c.every_s ? c.every_s - timed : 0;
  return v;
}

void Odometer::feed(double la, double lo, uint32_t now_ms) {
  if (!has) { has = true; lat = la; lon = lo; return; }
  double d = metres(lat, lon, la, lo);
  if (d < STEP_M) return;
  if (d < 5000) { total_m += d; stepped = true; step_ms = now_ms; }   // a bigger jump is a bad fix or a cold start
  lat = la; lon = lo;
}

uint32_t backoff_s(int failures) {
  if (failures <= 0) return 0;
  uint32_t s = 15u << (failures > 6 ? 6 : failures - 1);
  return s > 600 ? 600 : s;
}
}  // namespace wd
