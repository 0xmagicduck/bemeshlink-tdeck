#include "survey_core.h"
#include "radio_core.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace radio {

bool Scan::add(const uint8_t key[32], float here, float there, int16_t rssi) {
  if (find(key)) return false;
  ScanHit h;
  memcpy(h.key, key, 32);
  h.here = here;
  h.there = there;
  h.rssi = rssi;
  int i = n;
  while (i > 0 && hit[i - 1].weakest() < h.weakest()) i--;
  if (i >= N) return false;                       // full of better links
  if (n < N) n++;
  memmove(&hit[i + 1], &hit[i], (n - 1 - i) * sizeof h);
  hit[i] = h;
  return true;
}

const ScanHit* Scan::find(const uint8_t key[32]) const {
  for (int i = 0; i < n; i++)
    if (!memcmp(hit[i].key, key, 32)) return &hit[i];
  return nullptr;
}

void Neighbours::note(const uint8_t* id, int id_len, float snr, float rssi, uint32_t now) {
  if (id_len < 1 || id_len > 4) return;
  Neighbour* slot = nullptr;
  for (auto& x : e) {
    if (x.count && x.id_len == id_len && !memcmp(x.id, id, id_len)) { slot = &x; break; }
    if (!slot || (slot->count && (!x.count || x.last_ms < slot->last_ms))) slot = &x;   // empty, else oldest
  }
  if (!slot->count || slot->id_len != id_len || memcmp(slot->id, id, id_len)) {
    memset(slot, 0, sizeof *slot);
    memcpy(slot->id, id, id_len);
    slot->id_len = (uint8_t)id_len;
    slot->best = snr;
  }
  slot->count++;
  slot->snr_sum += snr;
  if (snr > slot->best) slot->best = snr;
  slot->last = snr;
  slot->rssi = rssi;
  slot->last_ms = now;
  float q = snr * 4;
  slot->hist[slot->head] = (int8_t)lroundf(q > 127 ? 127 : q < -128 ? -128 : q);
  slot->head = (slot->head + 1) % Neighbour::HIST;
  if (slot->filled < Neighbour::HIST) slot->filled++;
}

int Neighbours::count() const {
  int c = 0;
  for (auto& x : e) c += x.count != 0;
  return c;
}

int Neighbours::ranked(int* out, int max) const {
  int n = 0;
  auto better = [&](const Neighbour& a, const Neighbour& b) {
    return a.count != b.count ? a.count > b.count : a.mean() > b.mean();
  };
  for (int i = 0; i < N; i++) {
    if (!e[i].count) continue;
    int k = n;
    while (k > 0 && better(e[i], e[out[k - 1]])) k--;
    if (k >= max) continue;
    if (n < max) n++;
    memmove(&out[k + 1], &out[k], (n - 1 - k) * sizeof *out);
    out[k] = i;
  }
  return n;
}

// ---- day ----
Day::Slot& Day::slot(uint32_t now) {
  uint32_t id = now / SLOT_MS + 1;
  Slot& s = s_[id % SLOTS];
  if (s.id != id) s = Slot{id, 0, 0, 0, 0, 0, 0, 0};
  return s;
}

void Day::rx(uint32_t now, float rssi, float snr, uint32_t air) {
  Slot& s = slot(now);
  s.n++;
  s.rssi += rssi;
  s.snr += snr;
  s.rx_ms += air;
}

void Day::tx_total(uint32_t now, uint32_t total) {
  if (tx_seen_ && total != tx_last_) slot(now).tx_ms += total - tx_last_;
  tx_seen_ = true;
  tx_last_ = total;
}

void Day::noise(uint32_t now, int dbm) {
  Slot& s = slot(now);
  if (!dbm) return;
  s.noise += dbm;
  s.noise_n++;
}

DayPoint Day::at(uint32_t now, int i) const {
  DayPoint p{};
  uint32_t cur = now / SLOT_MS + 1;
  if (i < 0 || i >= SLOTS || cur + i < (uint32_t)SLOTS) return p;
  uint32_t id = cur - (SLOTS - 1 - i);
  const Slot& s = s_[id % SLOTS];
  if (!id || s.id != id) return p;
  uint32_t elapsed = id == cur ? now % SLOT_MS : SLOT_MS;
  if (elapsed < 60000) elapsed = 60000;   // one frame in the first second is not a full channel
  p.seen = true;
  p.packets = s.n;
  p.load_pct = (s.rx_ms + s.tx_ms) * 100.0f / elapsed;
  if (s.n) { p.has_rx = true; p.rssi = s.rssi / s.n; p.snr = s.snr / s.n; }
  if (s.noise_n) { p.has_noise = true; p.noise = (float)s.noise / s.noise_n; }
  return p;
}

DayStats Day::stats(uint32_t now) const {
  DayStats d{};
  float load = 0, noise = 0, lo = 0, hi = -999;
  int nn = 0;
  for (int i = 0; i < SLOTS; i++) {
    DayPoint p = at(now, i);
    if (!p.seen) continue;
    d.slots++;
    d.packets += p.packets;
    load += p.load_pct;
    if (p.load_pct >= d.load_peak) { d.load_peak = p.load_pct; d.peak_ago = SLOTS - 1 - i; }
    if (!p.has_noise) continue;
    noise += p.noise;
    if (!nn || p.noise < lo) lo = p.noise;
    if (p.noise > hi) hi = p.noise;
    nn++;
  }
  if (d.slots) d.load_avg = load / d.slots;
  if (nn) {
    d.noise_min = (int)lroundf(lo);
    d.noise_avg = (int)lroundf(noise / nn);
    d.noise_max = (int)lroundf(hi);
  }
  return d;
}

// ---- capture ----
const char* const CAPTURE_HEADER = "epoch,rssi,snr,len,type,route,hops,path,hex\n";

namespace {
struct Out {
  char* p;
  size_t max, len;
  bool ok;
  void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (!ok) return;
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(p + len, max - len, fmt, ap);
    va_end(ap);
    if (w < 0 || (size_t)w >= max - len) ok = false;
    else len += w;
  }
};
}  // namespace

int capture_line(char* out, size_t max, uint32_t epoch, float rssi, float snr, const uint8_t* raw, int len) {
  if (!max || !raw || len <= 0) return 0;
  Out o{out, max, 0, true};
  o.add("%u,%.0f,%.2f,%d,", (unsigned)epoch, rssi, snr, len);
  Frame f;
  if (decode(raw, len, f)) {
    o.add("%u,%u,%u,", f.type, f.route, f.hops);
    for (int h = 0; h < f.hops; h++) {
      if (h) o.add(">");
      for (int k = 0; k < f.hash_size; k++) o.add("%02x", f.path[h * f.hash_size + k]);
    }
    o.add(",");
  } else {
    o.add(",,,,");
  }
  for (int i = 0; i < len; i++) o.add("%02x", raw[i]);
  o.add("\n");
  return o.ok ? (int)o.len : 0;
}

// ---- report ----
namespace {
std::string quoted(const char* s) {
  std::string r = "\"";
  for (; s && *s; s++) {
    unsigned char c = *s;
    if (c == '"' || c == '\\') { r += '\\'; r += (char)c; }
    else if (c < 0x20) r += ' ';
    else r += (char)c;
  }
  return r + "\"";
}
std::string num(double v, int decimals = 1) {
  char b[32];
  snprintf(b, sizeof b, "%.*f", decimals, v);
  return b;
}
std::string hexs(const uint8_t* p, int n) {
  std::string r;
  char b[3];
  for (int i = 0; i < n; i++) { snprintf(b, sizeof b, "%02x", p[i]); r += b; }
  return r;
}
}  // namespace

std::string report_json(const ReportInfo& in, const Scan& scan, const Neighbours& nb, const Day& day,
                        uint32_t now, NameFn name) {
  std::string j;
  j.reserve(4096);
  char nm[48];
  j = "{\n\"node\":{\"name\":" + quoted(in.node) + ",\"public_key\":\"" + hexs(in.key, 32) + "\"},\n";
  j += "\"epoch\":" + std::to_string(in.epoch) + ",\"uptime_s\":" + std::to_string(in.uptime_s) + ",\n";
  if (in.has_pos) j += "\"position\":{\"lat\":" + num(in.lat, 5) + ",\"lon\":" + num(in.lon, 5) + "},\n";
  j += "\"radio\":{\"freq_mhz\":" + num(in.freq_mhz, 3) + ",\"bw_khz\":" + num(in.bw_khz) + ",\"sf\":" + std::to_string(in.sf) +
       ",\"cr\":" + std::to_string(in.cr) + ",\"tx_dbm\":" + std::to_string(in.tx_dbm) + "},\n";
  j += "\"frames\":" + std::to_string(in.frames) + ",\"tx_duty_pct\":" + num(in.duty_pct, 2) + ",\n";
  if (in.link_name)
    j += "\"link_test\":{\"name\":" + quoted(in.link_name) + ",\"sent\":" + std::to_string(in.link_sent) +
         ",\"ok\":" + std::to_string(in.link_ok) + "},\n";

  j += "\"scan\":[";
  for (int i = 0; i < scan.n; i++) {
    const ScanHit& h = scan.hit[i];
    nm[0] = 0;
    name(h.key, 32, nm, sizeof nm);
    j += std::string(i ? ",\n" : "\n") + "{\"name\":" + quoted(nm) + ",\"public_key\":\"" + hexs(h.key, 32) +
         "\",\"snr_here\":" + num(h.here, 2) + ",\"snr_there\":" + num(h.there, 2) +
         (h.rssi ? ",\"rssi_here\":" + std::to_string(h.rssi) : "") + "}";
  }
  j += "],\n\"neighbours\":[";
  int idx[Neighbours::N], n = nb.ranked(idx, Neighbours::N);
  for (int i = 0; i < n; i++) {
    const Neighbour& x = nb.e[idx[i]];
    nm[0] = 0;
    name(x.id, x.id_len, nm, sizeof nm);
    j += std::string(i ? ",\n" : "\n") + "{\"id\":\"" + hexs(x.id, x.id_len) + "\",\"name\":" + quoted(nm) +
         ",\"frames\":" + std::to_string(x.count) + ",\"snr_mean\":" + num(x.mean(), 2) + ",\"snr_best\":" + num(x.best, 2) +
         ",\"snr_last\":" + num(x.last, 2) + ",\"age_s\":" + std::to_string((now - x.last_ms) / 1000) + "}";
  }
  // one entry per 15 min listened: [minutes ago, load %, packets, noise, rssi, snr]
  j += "],\n\"day_columns\":[\"minutes_ago\",\"load_pct\",\"packets\",\"noise_dbm\",\"rssi_dbm\",\"snr_db\"],\n\"day\":[";
  bool first = true;
  for (int i = 0; i < Day::SLOTS; i++) {
    DayPoint p = day.at(now, i);
    if (!p.seen) continue;
    j += std::string(first ? "\n" : ",\n") + "[" + std::to_string((Day::SLOTS - 1 - i) * 15) + "," + num(p.load_pct, 2) + "," +
         std::to_string(p.packets) + "," + (p.has_noise ? num(p.noise, 0) : "null") + "," +
         (p.has_rx ? num(p.rssi, 0) + "," + num(p.snr, 1) : "null,null") + "]";
    first = false;
  }
  j += "]\n}\n";
  return j;
}

int report_message(char* out, size_t max, const Scan& scan, const char* best_name, int neighbours, const DayStats& d) {
  if (!max) return 0;
  char a[16], b[16], c[16], head[160], full[256];
  char tail[80] = "";
  size_t t = 0;
  if (d.noise_avg) t += snprintf(tail, sizeof tail, " Bruit %d dBm,", d.noise_avg);
  snprintf(tail + t, sizeof tail - t, " canal %s %% sur %d h.", fmt_dec(c, sizeof c, d.load_avg, 1), (d.slots + 3) / 4);
  const char* who = best_name && *best_name ? best_name : "inconnu";
  int keep = (int)strnlen(who, 40);
  for (;;) {   // too long for one message: the repeater's name gives way, not the figures
    while (keep > 0 && ((uint8_t)who[keep] & 0xC0) == 0x80) keep--;
    if (scan.n) {
      const ScanHit& h = scan.hit[0];
      snprintf(head, sizeof head, "%d répéteur%s m'entend%s, le mieux %.*s (SNR %s/%s dB)", scan.n, scan.n > 1 ? "s" : "",
               scan.n > 1 ? "ent" : "", keep, who, fmt_dec(a, sizeof a, h.there, 1), fmt_dec(b, sizeof b, h.here, 1));
    } else {
      snprintf(head, sizeof head, "%d relais entendu%s", neighbours, neighbours > 1 ? "s" : "");
    }
    snprintf(full, sizeof full, "Relevé BeMeshLink : %s.%s", head, tail);
    int over = (int)strlen(full) - (int)(max - 1);
    if (over <= 0 || !scan.n || keep <= 8) break;
    keep -= over < keep - 8 ? over : keep - 8;
  }
  size_t n = strlen(full);
  if (n >= max) {
    n = max - 1;
    while (n > 0 && ((uint8_t)full[n] & 0xC0) == 0x80) n--;   // the first byte left out continues a character
  }
  memcpy(out, full, n);
  out[n] = 0;
  return (int)n;
}
}  // namespace radio
