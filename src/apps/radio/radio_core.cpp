#include "radio_core.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace radio {

uint16_t meshcore_preamble(uint8_t sf) { return sf <= 8 ? 32 : 16; }

uint32_t lora_airtime_us(int len, uint8_t sf, float bw_khz, uint8_t cr, uint16_t preamble) {
  if (sf < 5 || sf > 12 || bw_khz <= 0 || len < 0) return 0;
  if (cr < 5 || cr > 8) cr = 5;
  double tsym_us = (double)(1u << sf) * 1000.0 / bw_khz;
  int de = tsym_us >= 16000.0 ? 1 : 0;
  // SF5/6 use a shorter sync and no header extra symbols (datasheet 6.1.4).
  double pre_sym = preamble + (sf < 7 ? 6.25 : 4.25);
  int num = 8 * len - 4 * sf + (sf < 7 ? 0 : 8) + 16 /*crc*/ + 20 /*explicit header*/;
  int den = 4 * (sf - 2 * de);
  int blocks = num > 0 ? (num + den - 1) / den : 0;
  double pay_sym = 8 + blocks * cr;
  return (uint32_t)lround((pre_sym + pay_sym) * tsym_us);
}

static const SubBand kBands[] = {
    {"h1.3", 863.0f, 865.0f, 0.1f},  {"h1.4", 865.0f, 868.0f, 1.0f},
    {"K", 868.0f, 868.6f, 1.0f},     {"L", 868.7f, 869.2f, 0.1f},
    {"P", 869.4f, 869.65f, 10.0f},   {"Q", 869.7f, 870.0f, 1.0f},
};

const SubBand* eu_subband(float f, float bw_khz) {
  double half = bw_khz / 2000.0;
  for (auto& b : kBands)
    if (f - half >= b.lo_mhz - 1e-4 && f + half <= b.hi_mhz + 1e-4) return &b;
  return nullptr;
}

bool is_flood(uint8_t route) { return route == ROUTE_FLOOD || route == ROUTE_T_FLOOD; }

bool decode(const uint8_t* raw, int len, Frame& o) {
  memset(&o, 0, sizeof o);
  if (!raw || len < 2) return false;
  int i = 0;
  o.header = raw[i++];
  o.route = o.header & 0x03;
  o.type = (o.header >> 2) & 0x0F;
  o.version = (o.header >> 6) & 0x03;
  o.transport = o.route == ROUTE_T_FLOOD || o.route == ROUTE_T_DIRECT;
  if (o.transport) {
    if (len < i + 5) return false;
    o.codes[0] = raw[i] | raw[i + 1] << 8;
    o.codes[1] = raw[i + 2] | raw[i + 3] << 8;
    i += 4;
  }
  uint8_t pl = raw[i++];
  o.hash_size = (pl >> 6) + 1;
  o.hops = pl & 63;
  if (o.hash_size == 4) return false;   // reserved
  int path_bytes = o.hash_size * o.hops;
  if (path_bytes > 64) return false;    // MAX_PATH_SIZE
  o.path = raw + i;
  i += path_bytes;
  if (i >= len) return false;           // no payload
  o.payload = raw + i;
  o.payload_len = len - i;
  return true;
}

static const char* const kShort[PT_COUNT] = {
    "Requête", "Réponse", "Message", "Accusé", "Annonce", "Canal", "Données", "Anonyme",
    "Chemin", "Trace", "Multipart", "Contrôle", "Type 12", "Type 13", "Type 14", "Brut"};
static const char* const kLong[PT_COUNT] = {
    "Requête chiffrée vers un nœud",
    "Réponse à une requête",
    "Message privé chiffré",
    "Accusé de réception",
    "Annonce d'identité d'un nœud",
    "Message sur un canal",
    "Données sur un canal",
    "Requête anonyme (connexion)",
    "Chemin retourné",
    "Trace de route avec SNR par saut",
    "Fragment d'un envoi multiple",
    "Contrôle ou découverte",
    "Type réservé", "Type réservé", "Type réservé",
    "Paquet brut d'application"};

const char* type_name(uint8_t t) { return kShort[t & 0x0F]; }
const char* type_long(uint8_t t) { return kLong[t & 0x0F]; }
const char* route_name(uint8_t r) { return is_flood(r) ? "Diffusion" : "Direct"; }

bool decode_advert(const uint8_t* p, int len, Advert& o) {
  memset(&o, 0, sizeof o);
  const int base = 32 + 4 + 64;   // pub key, timestamp, signature
  if (!p || len < base + 1) return false;
  o.ts = p[32] | p[33] << 8 | p[34] << 16 | (uint32_t)p[35] << 24;
  const uint8_t* a = p + base;
  int n = len - base, i = 1;
  uint8_t flags = a[0];
  o.node_type = flags & 0x0F;
  if (flags & 0x10) {
    if (n < i + 8) return false;
    int32_t lat, lon;
    memcpy(&lat, a + i, 4);
    memcpy(&lon, a + i + 4, 4);
    o.has_pos = lat || lon;
    o.lat = lat / 1e6;
    o.lon = lon / 1e6;
    i += 8;
  }
  if (flags & 0x20) i += 2;
  if (flags & 0x40) i += 2;
  if (i > n) return false;
  if (flags & 0x80) {
    int nl = n - i;
    if (nl > 32) nl = 32;
    memcpy(o.name, a + i, nl);
    o.name[nl] = 0;
  }
  return true;
}

static uint16_t u16(const uint8_t* p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t* p) { return u16(p) | (uint32_t)u16(p + 2) << 16; }

bool decode_status(const uint8_t* d, int len, RepeaterStatus& o) {
  memset(&o, 0, sizeof o);
  if (!d || len < 48) return false;   // older firmware stops after the dup counters
  o.batt_mv = u16(d);
  o.tx_queue = u16(d + 2);
  o.noise_floor = (int16_t)u16(d + 4);
  o.last_rssi = (int16_t)u16(d + 6);
  o.rx = u32(d + 8);
  o.tx = u32(d + 12);
  o.airtime_s = u32(d + 16);
  o.uptime_s = u32(d + 20);
  o.last_snr = (int16_t)u16(d + 42) / 4.0f;
  if (len >= 56) o.rx_errors = u32(d + 52);
  return true;
}

// ---- history ----
void History::rx(uint32_t now, float rssi, float snr, uint32_t air) {
  uint32_t slot = now / BUCKET_MS;
  B& b = b_[slot % BUCKETS];
  if (b.slot != slot || b.n == 0) b = {slot, 0, 0, 0, 0};
  b.rssi += rssi;
  b.snr += snr;
  if (b.n < 0xFFFF) b.n++;
  b.air_ms += air;
}

void History::tx_total(uint32_t now, uint32_t total) {
  if (!tx_seen_) { tx_seen_ = true; tx_last_ = total; return; }
  uint32_t d = total - tx_last_;
  tx_last_ = total;
  if (!d) return;
  uint32_t slot = now / 60000;
  int k = slot % TX_MINUTES;
  if (tx_slot_[k] != slot) { tx_slot_[k] = slot; tx_ms_[k] = 0; }
  tx_ms_[k] += d;
}

bool History::bucket(uint32_t now, int i, float& rssi, float& snr, int& count) const {
  uint32_t cur = now / BUCKET_MS;
  uint32_t want = cur - (BUCKETS - 1 - i);
  if (want > cur) { count = 0; return false; }   // before time zero
  const B& b = b_[want % BUCKETS];
  if (b.slot != want || !b.n) { count = 0; return false; }
  count = b.n;
  rssi = b.rssi / b.n;
  snr = b.snr / b.n;
  return true;
}

int History::packets_last_minute(uint32_t now) const {
  int total = 0;
  float r, s;
  for (int i = BUCKETS - 6; i < BUCKETS; i++) {
    int c;
    bucket(now, i, r, s, c);
    total += c;
  }
  return total;
}

float History::rx_busy_pct(uint32_t now) const {
  uint32_t cur = now / BUCKET_MS, air = 0;
  for (auto& b : b_)
    if (b.n && cur - b.slot < (uint32_t)BUCKETS) air += b.air_ms;
  return air * 100.0f / (BUCKETS * BUCKET_MS);
}

float History::tx_duty_pct(uint32_t now) const {
  uint32_t cur = now / 60000, air = 0;
  for (int k = 0; k < TX_MINUTES; k++)
    if (tx_ms_[k] && cur - tx_slot_[k] < (uint32_t)TX_MINUTES) air += tx_ms_[k];
  return air * 100.0f / 3600000.0f;
}

// ---- formatting ----
char* fmt_dec(char* out, size_t n, double v, int decimals) {
  if (fabs(v) < 0.5 * pow(10, -decimals)) v = 0;   // no "-0,0"
  snprintf(out, n, "%.*f", decimals, v);
  for (char* c = out; *c; c++) if (*c == '.') *c = ',';
  return out;
}

char* fmt_int(char* out, size_t n, uint32_t v) {
  char tmp[16];
  int len = snprintf(tmp, sizeof tmp, "%u", (unsigned)v);
  size_t j = 0;
  for (int i = 0; i < len && j + 1 < n; i++) {
    if (i && (len - i) % 3 == 0 && j + 1 < n) out[j++] = ' ';
    if (j + 1 < n) out[j++] = tmp[i];
  }
  out[j] = 0;
  return out;
}

const char* compass_point(float deg) {
  static const char* const p[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
  int k = (int)floorf(fmodf(deg + 360.0f + 22.5f, 360.0f) / 45.0f);
  return p[k & 7];
}
}  // namespace radio
