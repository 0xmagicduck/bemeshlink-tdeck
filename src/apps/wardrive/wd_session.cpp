#include "wd_session.h"
#include "wardrive_mesh.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/power.h"
#include "core/settings.h"
#include "core/sound.h"
#include "core/sys.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

namespace wds {
namespace {

constexpr uint32_t LISTEN_MS = 8000;      // echoes of a flood come back within a few seconds
constexpr uint32_t DISC_MS = 7000;        // answers are spread over a random delay (x4 retransmit delay)
constexpr uint16_t MIN_GAP_S = 30;        // automatic pings: every repeater relays each one
constexpr uint16_t MANUAL_GAP_S = 15;
constexpr uint32_t RX_FLUSH_MS = 60000;   // passive hearings: one RX item per repeater a minute ...
constexpr double RX_MOVE_M = 100;         // ... or per 100 m
constexpr float CAR_RSSI = -30;           // a repeater in the car: louder than anything else, says nothing
constexpr float MAX_HDOP = 5;             // about 25 m; the server's own client wants 50 m or better
constexpr uint32_t EARLIEST_TS = 1577836800;
constexpr int HIST = 16;
// Queue: segment files of at most one upload batch, /wardrive/qNNNNN.jsonl, one JSON item a line.
constexpr int SEG_ITEMS = 50;             // the server takes 1 to 50 items a request
constexpr uint32_t SEG_BYTES = 12 * 1024;
constexpr uint32_t MAX_SEGS = 24;         // ~290 KB, ~1200 items; RX stops at two thirds
constexpr uint32_t BATCH_WAIT_MS = 60000; // while driving, an open segment is sent once a minute
constexpr uint32_t TRAIL_MAX_ROWS = 2000; // ~90 KB
constexpr const char* SESSION_PATH = "/wardrive/session.bin";
constexpr const char* API_KEY = "brumesh";   // the public key every bemeshlink.app client uses
constexpr uint32_t SAVED_MAGIC_V1 = 0x57440001;   // stats + repeater ids only
constexpr uint32_t SAVED_MAGIC = 0x57440002;
constexpr int MAX_REPS = 64;

Config g_cfg;
Stats g_stats;
bool g_running;
Phase g_phase = Phase::Off;
wd::Verdict g_verdict;
wd::SchedState g_sched;
wd::Odometer g_odo;
wd::Covered g_cov;
bool g_skipped;
uint32_t g_changes;

Result g_live;
wd::Where g_where;
uint32_t g_until, g_tag;
uint8_t g_sent[184];   // MAX_PACKET_PAYLOAD: a 31-character node name makes a 67-byte ping
int g_sent_len;
float g_speed;          // GPS speed and satellites at the ping, for the trail
uint8_t g_sats;

Result* g_hist;   // ring in PSRAM
int g_hist_n, g_hist_head;

Repeater* g_reps;   // PSRAM
int g_nreps;

struct Rx { char id[9]; float snr; wd::Where w; };
Rx g_rx[12];
int g_nrx;
uint32_t g_rx_since;

uint32_t g_qhead, g_qtail, g_items, g_uploaded, g_lost, g_tail_bytes, g_tail_opened, g_next_try;
int g_tail_items, g_failures, g_last_status, g_inflight_items, g_inflight_lines;
bool g_inflight;
uint32_t g_trail_rows;

void changed() { g_changes++; }
uint32_t now_ms() { return sys::millis(); }

uint32_t epoch_of(const gps::Fix& f) {
  if (f.epoch >= EARLIEST_TS) return f.epoch;
  uint32_t t = mesh_api::now();
  return t >= EARLIEST_TS ? t : 0;
}

wd::Where where_of(const gps::Fix& f) {
  wd::Where w;
  w.ts = epoch_of(f);
  w.lat = f.lat;
  w.lon = f.lon;
  w.has_alt = f.sats >= 4;   // a 3D fix
  w.alt_m = f.alt_m;
  return w;
}

wd::Origin origin() {
  wd::Origin o;
  mesh_api::SelfInfo s = mesh_api::self();
  snprintf(o.contact, sizeof o.contact, "%02X%02X%02X%02X", s.pub_key[0], s.pub_key[1], s.pub_key[2], s.pub_key[3]);
  mesh_api::RadioStats r = mesh_api::radio();
  o.tx_dbm = r.tx_power_dbm;
  o.freq_mhz = r.freq_mhz;
  return o;
}

wd::SchedConfig sched_config() {
  return {g_cfg.dist_m, g_cfg.every_s, MIN_GAP_S, g_cfg.privacy_m, g_cfg.has_home, g_cfg.home_lat, g_cfg.home_lon};
}

// ---------------------------------------------------------------- queue
void seg_path(uint32_t i, char* out) { snprintf(out, 32, "/wardrive/q%05u.jsonl", (unsigned)(i % 100000)); }
void q_save() {
  settings::set_int("wd_qh", (int32_t)g_qhead);
  settings::set_int("wd_qt", (int32_t)g_qtail);
}
void seal() {
  if (!g_tail_items) return;
  g_qtail++;
  g_tail_items = 0;
  g_tail_bytes = 0;
  q_save();
}
int count_lines(const char* b, uint32_t len) {
  int n = 0;
  for (uint32_t i = 0; i < len; i++) n += b[i] == '\n';
  return n;
}

// Items of one ping (or one RX flush) go in with a single append: SPIFFS writes are slow.
struct Batch {
  std::string text;
  int n = 0;
  void add(const char* line, int len) {
    if (len <= 0) return;
    text.append(line, len);
    text += '\n';
    n++;
  }
};

// low_value: passive RX hearings, the first thing to go when the queue fills up
bool enqueue(const Batch& b, bool low_value) {
  if (!b.n) return false;
  uint32_t used = g_qtail - g_qhead + 1;
  bool needs_new = g_tail_items + b.n > SEG_ITEMS || g_tail_bytes + b.text.size() > SEG_BYTES;
  if (needs_new) used++;
  if (used > MAX_SEGS || (low_value && used > MAX_SEGS * 2 / 3)) {
    g_lost += b.n;
    return false;
  }
  if (needs_new) seal();
  char path[32];
  seg_path(g_qtail, path);
  if (!sys::file_append(path, b.text.data(), b.text.size())) { g_lost += b.n; return false; }
  if (!g_tail_items) g_tail_opened = now_ms();
  g_tail_items += b.n;
  g_tail_bytes += b.text.size();
  g_items += b.n;
  return true;
}

void q_boot() {
  g_qhead = (uint32_t)settings::get_int("wd_qh", 0);
  g_qtail = (uint32_t)settings::get_int("wd_qt", 0);
  if (g_qtail < g_qhead || g_qtail - g_qhead > MAX_SEGS) g_qtail = g_qhead;   // corrupt indexes: start clean
  char* buf = (char*)malloc(SEG_BYTES + 1024);
  if (!buf) return;
  for (uint32_t i = g_qhead; i <= g_qtail; i++) {
    char path[32];
    uint32_t len = 0;
    seg_path(i, path);
    if (!sys::file_read(path, buf, SEG_BYTES + 1024, len)) len = 0;
    int n = count_lines(buf, len);
    if (i == g_qtail && len && buf[len - 1] != '\n' && sys::file_append(path, "\n", 1)) {
      n++;   // a torn last line (power cut mid-append): end it so the next append starts a clean line
      len++;
    }
    g_items += n;
    if (i == g_qtail) { g_tail_items = n; g_tail_bytes = len; }
  }
  free(buf);
  g_tail_opened = now_ms();
}

void drop_head() {
  char path[32];
  seg_path(g_qhead, path);
  sys::file_remove(path);
  g_qhead++;
  q_save();
}

void on_reply(const net::Response& r, void*) {
  g_inflight = false;
  g_last_status = r.status;
  int n = g_inflight_items, lines = g_inflight_lines;   // lines: what g_items counted, torn ones included
  if (r.status >= 200 && r.status < 300) {
    int got = wd::parse_upload_reply(r.body.c_str());
    g_uploaded += got >= 0 ? (uint32_t)got : (uint32_t)n;
    settings::set_int("wd_up", (int32_t)g_uploaded);   // so "Synchronisé" survives a reboot
    g_items = g_items > (uint32_t)lines ? g_items - lines : 0;
    drop_head();
    g_failures = 0;
    g_next_try = 0;   // more sealed segments go at once
  } else if (r.status == 400 || r.status == 413 || r.status == 422) {
    // malformed for this server: retrying would never succeed (the server's own client drops these too)
    g_lost += n;
    g_items = g_items > (uint32_t)lines ? g_items - lines : 0;
    drop_head();
  } else {
    // offline, rate limited, server down or key refused: keep the batch and try again later
    g_failures++;
    g_next_try = now_ms() + wd::backoff_s(g_failures) * 1000;
  }
  changed();
}

bool send_head() {
  if (g_qhead >= g_qtail) return false;   // nothing sealed
  char path[32];
  seg_path(g_qhead, path);
  uint32_t cap = SEG_BYTES + 1024, len = 0;
  char* buf = (char*)malloc(cap);
  char* body = (char*)malloc(cap + 32);
  int items = 0, blen = -1;
  if (buf && body && !sys::file_read(path, buf, cap, len)) len = 0;
  if (buf && body) blen = wd::batch_body(buf, len, body, cap + 32, &items);
  if (buf && body && (blen < 0 || items == 0)) {   // missing, empty or torn segment: skip it
    uint32_t lines = (uint32_t)count_lines(buf, len);
    g_items = g_items > lines ? g_items - lines : 0;
    drop_head();
  }
  if (!buf || !body || blen < 0 || items == 0) {
    free(buf); free(body);
    return false;
  }
  std::string payload(body, blen);
  int lines = count_lines(buf, len);
  free(buf); free(body);
  char url[160];
  snprintf(url, sizeof url, "%s/api/v1/wardrive", net::api_base());
  g_inflight = true;
  g_inflight_items = items;
  g_inflight_lines = lines;
  net::request("POST", url, payload, "application/json", on_reply, nullptr, API_KEY);
  changed();
  return true;
}

void upload_tick() {
  if (g_inflight || !g_cfg.auto_upload || !g_items || net::state() != net::State::Online) return;
  uint32_t now = now_ms();
  if (g_next_try && (int32_t)(now - g_next_try) < 0) return;
  if (g_qhead == g_qtail) {
    // only the open segment: fill it a little while driving, so one request carries several pings
    if (g_running && g_tail_items < 10 && now - g_tail_opened < BATCH_WAIT_MS) return;
    seal();
  }
  send_head();
}

// ---------------------------------------------------------------- session file and trail
struct SavedV1 {
  uint32_t magic;
  Stats stats;
  int nids;
  char ids[64][9];
  uint32_t trail_rows;
};
// Written up to the last repeater in use, so a short session stays a few hundred bytes.
struct Saved {
  uint32_t magic;
  Stats stats;
  uint32_t trail_rows;
  int nreps;
  Repeater reps[MAX_REPS];
};
constexpr uint32_t saved_size(int n) { return offsetof(Saved, reps) + n * sizeof(Repeater); }

void save_session() {
  Saved* s = (Saved*)calloc(1, sizeof(Saved));
  if (!s) return;
  s->magic = SAVED_MAGIC;
  s->stats = g_stats;
  s->trail_rows = g_trail_rows;
  s->nreps = g_reps ? g_nreps : 0;
  if (s->nreps) memcpy(s->reps, g_reps, s->nreps * sizeof(Repeater));
  sys::file_write(SESSION_PATH, s, saved_size(s->nreps));
  free(s);
}

void load_session() {
  constexpr uint32_t cap = sizeof(Saved) > sizeof(SavedV1) ? sizeof(Saved) : sizeof(SavedV1);
  void* buf = calloc(1, cap);
  uint32_t len = 0;
  if (!buf || !g_reps || !sys::file_read(SESSION_PATH, buf, cap, len) || len < offsetof(Saved, reps)) { free(buf); return; }
  Saved* s = (Saved*)buf;
  SavedV1* v1 = (SavedV1*)buf;
  if (s->magic == SAVED_MAGIC && s->nreps >= 0 && s->nreps <= MAX_REPS && len == saved_size(s->nreps)) {
    g_stats = s->stats;
    g_trail_rows = s->trail_rows;
    g_nreps = s->nreps;
    memcpy(g_reps, s->reps, g_nreps * sizeof(Repeater));
  } else if (v1->magic == SAVED_MAGIC_V1 && len == sizeof(SavedV1)) {
    // the layout before per-repeater aggregates: keep the counters and the ids, the rest starts empty
    g_stats = v1->stats;
    g_trail_rows = v1->trail_rows;
    g_nreps = v1->nids < 0 || v1->nids > MAX_REPS ? 0 : v1->nids;
    memset(g_reps, 0, MAX_REPS * sizeof(Repeater));
    for (int i = 0; i < g_nreps; i++) memcpy(g_reps[i].id, v1->ids[i], 8);
  }
  for (int i = 0; i < g_nreps; i++) g_reps[i].id[8] = 0;
  g_odo.total_m = g_stats.dist_m;
  free(buf);
}

void trail_row(const Result& r, const wd::Where& w) {
  if (g_trail_rows >= TRAIL_MAX_ROWS) return;
  char row[112], snr[16] = "";
  float best;
  if (r.best_snr(best)) snprintf(snr, sizeof snr, "%.2f", best);
  int n = snprintf(row, sizeof row, "%u,%.6f,%.6f,%d,%s,%.1f,%u\n", (unsigned)w.ts, w.lat, w.lon, r.unique(), snr,
                   g_speed, g_sats);
  if (sys::file_append(TRAIL_PATH, row, n)) g_trail_rows++;
}

// A session resumed after a reboot: the places already pinged come back from the trail.
void cov_from_trail() {
  uint32_t cap = TRAIL_MAX_ROWS * 64, len = 0;
  char* buf = (char*)malloc(cap + 1);
  if (buf && sys::file_read(TRAIL_PATH, buf, cap, len)) {
    buf[len] = 0;
    for (char* p = strchr(buf, '\n'); p; p = strchr(p, '\n')) {   // the first line is the header
      double la, lo;
      if (sscanf(++p, "%*u,%lf,%lf", &la, &lo) == 2) g_cov.add(la, lo);
    }
  }
  free(buf);
}

Repeater* find_or_add(const wd::Heard& h) {
  if (!g_reps) return nullptr;
  for (int i = 0; i < g_nreps; i++) {
    Repeater& r = g_reps[i];
    // has_remote: the key came from a discovery answer; else it is only a guess from the contacts
    bool same = h.disc && r.has_remote ? !memcmp(r.key, h.key, r.key_len)
                : h.disc            ? wd::id_of_key(r.id, h.key, 32)
                : r.key_len         ? wd::id_of_key(h.id, r.key, r.key_len)
                                    : wd::same_id(h.id, r.id);
    if (!same) continue;
    if (strlen(h.id) > strlen(r.id)) snprintf(r.id, sizeof r.id, "%s", h.id);
    return &r;
  }
  if (g_nreps >= MAX_REPS) return nullptr;
  Repeater* p = &g_reps[g_nreps++];
  memset(p, 0, sizeof *p);
  snprintf(p->id, sizeof p->id, "%s", h.id);
  return p;
}

// Folds one ping into the per-repeater aggregates (an echo and an answer from one repeater count once).
void note_repeaters(const Result& r) {
  for (int i = 0; i < r.n; i++) {
    const wd::Heard& h = r.heard[i];
    Repeater* p = find_or_add(h);
    if (!p) continue;
    bool first = true;
    for (int j = 0; j < i && first; j++) first = !wd::same_heard(r.heard[j], h);
    if (first) { p->heard++; p->last_ts = r.ts; }
    if (h.has_snr && (!p->has_snr || h.snr > p->snr)) { p->has_snr = true; p->snr = h.snr; }
    if (h.disc) {
      if (!p->has_remote || h.remote_snr > p->remote_snr) { p->has_remote = true; p->remote_snr = h.remote_snr; }
      if (p->key_len != 8 || memcmp(p->key, h.key, 8)) {   // the real key beats a guess from a one-byte hop id
        memcpy(p->key, h.key, 8);
        p->key_len = 8;
        p->has_pos = false;
        p->far_m = 0;
      }
    }
    if (!p->has_pos) {
      mesh_api::Contact c;
      if (find_contact(p->id, p->key, p->key_len, c)) {
        if (!p->key_len) { memcpy(p->key, c.pub_key, 8); p->key_len = 8; }
        if (c.lat_e6 || c.lon_e6) { p->has_pos = true; p->lat_e6 = c.lat_e6; p->lon_e6 = c.lon_e6; }
      }
    }
    if (p->has_pos) {   // every entry: the position may only be known from this ping's discovery answer
      float d = (float)wd::metres(p->lat_e6 / 1e6, p->lon_e6 / 1e6, r.lat, r.lon);
      if (d > p->far_m) p->far_m = d;
    }
  }
  g_stats.repeaters = g_nreps;
}

// ---------------------------------------------------------------- passive hearings
void rx_note(const char* id, float snr) {
  gps::Fix f = wd_mesh::fix();
  if (!fix_ok(f) || wd::in_privacy_zone(sched_config(), f.lat, f.lon)) return;   // RX items carry the position too
  for (int i = 0; i < g_nrx; i++) {
    if (strcmp(g_rx[i].id, id)) continue;
    if (snr > g_rx[i].snr) { g_rx[i].snr = snr; g_rx[i].w = where_of(f); }
    return;
  }
  if (g_nrx >= (int)(sizeof g_rx / sizeof g_rx[0])) return;
  if (!g_nrx) g_rx_since = now_ms();
  Rx& r = g_rx[g_nrx++];
  snprintf(r.id, sizeof r.id, "%s", id);
  r.snr = snr;
  r.w = where_of(f);
}

void rx_flush(bool force) {
  if (!g_nrx) return;
  if (!force && now_ms() - g_rx_since < RX_FLUSH_MS) {
    gps::Fix f = wd_mesh::fix();
    if (!f.valid || wd::metres(g_rx[0].w.lat, g_rx[0].w.lon, f.lat, f.lon) < RX_MOVE_M) return;
  }
  wd::Origin o = origin();
  char line[512];
  Batch b;
  for (int i = 0; i < g_nrx; i++) b.add(line, wd::encode_rx(g_rx[i].w, o, g_rx[i].id, g_rx[i].snr, line, sizeof line));
  enqueue(b, true);
  g_nrx = 0;
  changed();
}

// ---------------------------------------------------------------- pinging
bool begin_ping(bool manual, const gps::Fix& f) {
  char text[24];
  snprintf(text, sizeof text, "bm %08x", (unsigned)wd_mesh::random32());
  g_sent_len = wd_mesh::send_ping(text, g_sent, sizeof g_sent);
  if (!g_sent_len) return false;
  g_where = where_of(f);
  g_speed = g_odo.moving(now_ms()) ? f.speed_kmh : 0;
  g_sats = f.sats;
  g_cov.add(f.lat, f.lon);
  g_skipped = false;
  memset(&g_live, 0, sizeof g_live);
  g_live.ts = g_where.ts;
  g_live.lat = f.lat;
  g_live.lon = f.lon;
  g_live.manual = manual;
  g_sched = {true, f.lat, f.lon, now_ms() / 1000, 0};
  g_phase = Phase::Pinging;
  g_until = now_ms() + LISTEN_MS;
  changed();
  return true;
}

void finish_ping(bool sound) {
  wd::Origin o = origin();
  char line[700];
  Batch b;
  b.add(line, wd::encode_tx(g_where, o, g_live.heard, g_live.n, line, sizeof line));
  if (g_live.disc) {
    bool any = false;
    for (int i = 0; i < g_live.n; i++) {
      if (!g_live.heard[i].disc) continue;
      any = true;
      b.add(line, wd::encode_disc(g_where, o, &g_live.heard[i], line, sizeof line));
    }
    if (!any) b.add(line, wd::encode_disc(g_where, o, nullptr, line, sizeof line));
  }
  enqueue(b, false);
  g_stats.pings++;
  if (g_live.n) g_stats.answered++;
  note_repeaters(g_live);
  if (sound && g_cfg.sound) sound::ping_result(g_live.unique());
  trail_row(g_live, g_where);
  if (g_hist) {
    g_hist_head = (g_hist_head + 1) % HIST;
    g_hist[g_hist_head] = g_live;
    if (g_hist_n < HIST) g_hist_n++;
  }
  g_stats.dist_m = (float)g_odo.total_m;
  save_session();
  g_phase = Phase::Waiting;
  changed();
}

void on_event(const mesh_api::Event& ev, void*) {
  if (!g_running) return;
  bool listening = g_phase == Phase::Pinging || g_phase == Phase::Discovering;
  if (ev.type == mesh_api::EV_RX_RAW) {
    if (ev.rssi >= CAR_RSSI) return;
    wd::Pkt p;
    if (!wd::parse_packet(ev.raw, ev.raw_len, p)) return;
    char id[9];
    if (listening && p.type == wd::PT_GRP_TXT && p.hops && p.payload_len == g_sent_len &&
        !memcmp(p.payload, g_sent, g_sent_len)) {
      // our ping, relayed: the first hop heard us; its SNR is ours to keep only when heard directly
      wd::hop_hex(p, 0, id);
      wd::heard_add_echo(g_live.heard, g_live.n, id, p.hops == 1, ev.snr);
      changed();
      return;
    }
    if (wd::direct_hop(p, id)) rx_note(id, ev.snr);
  } else if (ev.type == mesh_api::EV_CONTROL && g_phase == Phase::Discovering) {
    wd::DiscAnswer a;
    if (!wd::parse_disc_answer(ev.raw, ev.raw_len, a) || a.tag != g_tag) return;
    float rssi = ev.rssi ? ev.rssi : mesh_api::radio().last_rssi;   // the device reports it through the radio
    if (wd::heard_add_disc(g_live.heard, g_live.n, a, ev.snr, (int16_t)rssi)) changed();
  }
}

void load_config() {
  g_cfg.dist_m = (uint16_t)settings::get_int("wd_dist", 150);
  g_cfg.every_s = (uint16_t)settings::get_int("wd_every", 120);
  g_cfg.privacy_m = (uint16_t)settings::get_int("wd_priv", 0);
  g_cfg.disc = settings::get_int("wd_disc", 1) != 0;
  g_cfg.skip_covered = settings::get_int("wd_skip", 1) != 0;
  g_cfg.sound = settings::get_int("wd_snd", 1) != 0;
  g_cfg.auto_upload = settings::get_int("wd_auto", 1) != 0;
  g_cfg.has_home = settings::get_int("wd_home", 0) != 0;
  g_cfg.home_lat = settings::get_int("wd_hlat", 0) / 1e6;
  g_cfg.home_lon = settings::get_int("wd_hlon", 0) / 1e6;
}
}  // namespace

// ---------------------------------------------------------------- public
int Result::unique() const {
  int u = 0;
  for (int i = 0; i < n; i++) {
    bool seen = false;
    for (int j = 0; j < i && !seen; j++) seen = wd::same_heard(heard[i], heard[j]);
    u += !seen;
  }
  return u;
}

bool Result::best_snr(float& out) const {
  bool any = false;
  for (int i = 0; i < n; i++)
    if (heard[i].has_snr && (!any || heard[i].snr > out)) { out = heard[i].snr; any = true; }
  return any;
}

void boot() {
  wd_mesh::poll();   // lets the simulator reset its files before they are read
  load_config();
  g_hist = (Result*)calloc(HIST, sizeof(Result));
  g_reps = (Repeater*)calloc(MAX_REPS, sizeof(Repeater));
  g_cov.init(TRAIL_MAX_ROWS);
  g_uploaded = (uint32_t)settings::get_int("wd_up", 0);
  q_boot();
  load_session();
  mesh_api::subscribe(on_event, nullptr);
  power::at_off([] { if (g_running) { rx_flush(true); save_session(); } });   // the session resumes at boot
  if (settings::get_int("wd_run", 0)) {   // rebooted mid-session (power cut in the car): carry on
    cov_from_trail();
    g_running = true;
    g_stats.ended = 0;
    g_phase = Phase::WaitFix;
  }
}

void loop() {
  wd_mesh::poll();
  upload_tick();
  if (!g_running) return;
  uint32_t now = now_ms();
  gps::Fix f = wd_mesh::fix();
  bool ok = fix_ok(f);
  if (ok) {
    g_odo.feed(f.lat, f.lon, now);
    if ((float)g_odo.total_m != g_stats.dist_m) { g_stats.dist_m = (float)g_odo.total_m; changed(); }
  }
  if (g_phase == Phase::Pinging) {
    if ((int32_t)(now - g_until) < 0) return;
    if (g_cfg.disc) {
      uint8_t req[wd::DISC_REQ_LEN];
      g_tag = wd_mesh::random32();
      wd::disc_request(g_tag, req);
      g_live.disc = wd_mesh::send_discovery(req, sizeof req);
    }
    if (g_live.disc) {
      g_phase = Phase::Discovering;
      g_until = now + DISC_MS;
      changed();
    } else {
      finish_ping(true);
    }
    return;
  }
  if (g_phase == Phase::Discovering) {
    if ((int32_t)(now - g_until) >= 0) finish_ping(true);
    return;
  }
  rx_flush(false);
  wd::Verdict v = wd::decide(sched_config(), g_sched, ok, f.lat, f.lon, now / 1000, g_cfg.skip_covered ? &g_cov : nullptr);
  Phase p = v.d == wd::Decision::NoFix ? Phase::WaitFix : v.d == wd::Decision::Privacy ? Phase::Privacy : Phase::Waiting;
  if (p != g_phase || v.d != g_verdict.d || v.wait_s != g_verdict.wait_s || v.left_m != g_verdict.left_m) changed();
  g_phase = p;
  g_verdict = v;
  if (v.d == wd::Decision::Ping) begin_ping(false, f);
  if (v.d == wd::Decision::Covered) {
    // measure from here as if a ping had gone, but keep the real ping's time: no airtime was spent
    g_sched.pinged = true;
    g_sched.lat = f.lat;
    g_sched.lon = f.lon;
    g_sched.skipped_s = now / 1000;
    g_skipped = true;
  }
}

bool running() { return g_running; }

void start() {
  if (g_running) return;
  g_running = true;
  settings::set_int("wd_run", 1);
  memset(&g_stats, 0, sizeof g_stats);
  g_stats.started = epoch_of(wd_mesh::fix());
  if (!g_stats.started) g_stats.started = mesh_api::now();
  g_nreps = 0;
  g_cov.clear();
  g_skipped = false;
  g_odo = wd::Odometer();
  g_sched = {false, 0, 0, 0, 0};
  g_hist_n = 0;
  g_nrx = 0;
  memset(&g_live, 0, sizeof g_live);
  const char* header = "ts,lat,lon,heard_count,best_snr,speed_kmh,sats\n";   // the map reads the first five
  sys::file_write(TRAIL_PATH, header, strlen(header));
  g_trail_rows = 0;
  g_phase = Phase::WaitFix;
  save_session();
  changed();
}

void stop() {
  if (!g_running) return;
  if (g_phase == Phase::Pinging || g_phase == Phase::Discovering) finish_ping(false);   // keep what was heard
  rx_flush(true);
  g_running = false;
  settings::set_int("wd_run", 0);
  g_phase = Phase::Off;
  g_stats.ended = epoch_of(wd_mesh::fix());   // the clock the start was read from
  if (!g_stats.ended) g_stats.ended = mesh_api::now();
  save_session();
  seal();             // the next upload pass sends everything
  g_next_try = 0;
  changed();
}

int ping_now() {
  if (!g_running || g_phase == Phase::Pinging || g_phase == Phase::Discovering) return -1;
  gps::Fix f = wd_mesh::fix();
  if (!fix_ok(f) || wd::in_privacy_zone(sched_config(), f.lat, f.lon)) return -1;
  uint32_t since = now_ms() / 1000 - g_sched.at_s;
  if (g_sched.pinged && since < MANUAL_GAP_S) return MANUAL_GAP_S - since;
  return begin_ping(true, f) ? 0 : -1;
}

Phase phase() { return g_phase; }
wd::Verdict verdict() { return g_verdict; }
bool skipped() { return g_skipped; }
bool moving() { return g_running && g_odo.moving(now_ms()); }
uint32_t phase_left_ms() {
  int32_t d = (int32_t)(g_until - now_ms());
  return d > 0 ? d : 0;
}
const Result& live() { return g_live; }
int history_count() { return g_hist ? g_hist_n : 0; }
const Result& history(int i) { return g_hist[((g_hist_head - i) % HIST + HIST) % HIST]; }
const Stats& stats() { return g_stats; }
int repeater_count() { return g_reps ? g_nreps : 0; }
const Repeater& repeater(int i) { return g_reps[i]; }

bool find_contact(const char* id, const uint8_t* key, int key_len, mesh_api::Contact& c) {
  if (key && key_len) return mesh_api::contact_find(key, key_len, c);
  uint8_t prefix[4];
  int len = (int)strlen(id) / 2;
  for (int i = 0; i < len && i < 4; i++) {
    unsigned v;
    sscanf(id + 2 * i, "%2x", &v);
    prefix[i] = (uint8_t)v;
  }
  return len > 0 && mesh_api::contact_find(prefix, len < 4 ? len : 4, c);
}

Queue queue() {
  Queue q;
  q.items = g_items;
  q.uploaded = g_uploaded;
  q.lost = g_lost;
  q.busy = g_inflight;
  q.online = net::state() == net::State::Online;
  int32_t d = g_next_try ? (int32_t)(g_next_try - now_ms()) : 0;
  q.retry_in_s = d > 0 ? (d + 999) / 1000 : 0;
  q.last_status = g_last_status;
  return q;
}

bool upload_now() {
  if (g_inflight || !g_items || net::state() != net::State::Online) return false;
  seal();
  g_next_try = 0;
  return send_head();
}

Config& config() { return g_cfg; }

void save_config() {
  settings::set_int("wd_dist", g_cfg.dist_m);
  settings::set_int("wd_every", g_cfg.every_s);
  settings::set_int("wd_priv", g_cfg.privacy_m);
  settings::set_int("wd_disc", g_cfg.disc);
  settings::set_int("wd_skip", g_cfg.skip_covered);
  settings::set_int("wd_snd", g_cfg.sound);
  settings::set_int("wd_auto", g_cfg.auto_upload);
  settings::set_int("wd_home", g_cfg.has_home);
  settings::set_int("wd_hlat", (int32_t)(g_cfg.home_lat * 1e6));
  settings::set_int("wd_hlon", (int32_t)(g_cfg.home_lon * 1e6));
  changed();
}

bool set_home_here() {
  gps::Fix f = wd_mesh::fix();
  if (!fix_ok(f)) return false;
  g_cfg.has_home = true;
  g_cfg.home_lat = f.lat;
  g_cfg.home_lon = f.lon;
  if (!g_cfg.privacy_m) g_cfg.privacy_m = 500;
  save_config();
  return true;
}

gps::Fix fix() { return wd_mesh::fix(); }
bool fix_ok(const gps::Fix& f) { return f.valid && (f.hdop <= 0 || f.hdop <= MAX_HDOP) && epoch_of(f) != 0; }
uint32_t changes() { return g_changes; }
}  // namespace wds
