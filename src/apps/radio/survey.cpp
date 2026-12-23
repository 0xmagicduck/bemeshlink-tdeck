// Field survey screens: who hears me (zero-hop discovery), passive neighbour ranking, channel load and
// noise floor over 24 h, packet capture to SD, and the report that sums them up (SD, channel, QR).
// Data lives in PSRAM from boot; the logic is in survey_core.cpp.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <new>
#include "radio_ui.h"
#include "survey_core.h"
#include "radio_core.h"
#include "radio_mesh.h"
#include "apps/map/map_live.h"
#include "apps/wardrive/wd_core.h"
#include "core/gps.h"
#include "core/net.h"
#include "core/storage.h"
#include "core/power.h"

using namespace radioui;

namespace survey {
namespace {

constexpr uint32_t SCAN_MS = 8000, SCAN_GAP_MS = 30000;   // every repeater in range transmits to answer
constexpr int CAP_BUF = 8192;
constexpr int64_t CAP_MAX = 20 * 1024 * 1024;            // per daily file
constexpr int NEIGH_ROWS = 16;

struct Data {
  radio::Day day;
  radio::Neighbours nb;
  radio::Scan scan, prev;
  char cap[CAP_BUF];
  lv_point_precise_t spark[NEIGH_ROWS][radio::Neighbour::HIST];
};
Data* g_d;

uint32_t g_noise_ms;
bool g_noise_started;

bool g_scanning;
uint32_t g_scan_ms, g_tag;
bool g_scanned;

bool g_capture;
int g_cap_len;
uint32_t g_cap_ms, g_cap_frames, g_cap_lost;
char g_cap_path[48];

// widgets of the page on screen
struct {
  lv_obj_t *col, *status, *chip_l, *list;
  lv_obj_t* rows[NEIGH_ROWS];
  int row_idx[NEIGH_ROWS], nrows, shown;
  lv_obj_t *chart, *stats, *tabs, *qr_box, *qr_hint;
  lv_chart_series_t* series;
  bool was_scanning;
} w;

int g_one;            // neighbour on the detail page (index in the table)
int g_metric;         // 24 h chart: 0 load, 1 noise, 2 rssi, 3 snr

void sample(uint32_t now) {
  g_d->day.tx_total(now, radio::tx_airtime_total_ms());
  if (g_noise_started && now - g_noise_ms < 60000) return;
  g_noise_started = true;
  g_noise_ms = now;
  g_d->day.noise(now, radio::noise_floor_dbm());
}

// ---------------------------------------------------------------- capture
bool stamp(char* out, size_t n, const char* fmt) {
  uint32_t e = radio::epoch_now();
  if (e < 1700000000) return false;
  time_t t = e;
  struct tm tm;
  localtime_r(&t, &tm);
  return strftime(out, n, fmt, &tm) > 0;
}

void capture_stop(const char* why) {
  g_capture = false;
  if (why) ui::toast(why, ui::Toast::Error);
}

void flush() {
  if (!g_cap_len) return;
  char day[16] = "sans-date";
  stamp(day, sizeof day, "%Y%m%d");
  snprintf(g_cap_path, sizeof g_cap_path, "/captures/%s.csv", day);
  int64_t size = storage::size(g_cap_path);
  bool ok = size < CAP_MAX;
  if (ok && size < 0) ok = storage::append(g_cap_path, radio::CAPTURE_HEADER, strlen(radio::CAPTURE_HEADER));
  if (ok) ok = storage::append(g_cap_path, g_d->cap, g_cap_len);
  g_cap_len = 0;
  if (!ok) capture_stop(size >= CAP_MAX ? "Capture arrêtée : fichier plein (20 Mo)." : "Capture arrêtée : écriture sur la carte impossible.");
}

void capture(const mesh_api::Event& ev) {
  if (!g_capture) return;
  if (CAP_BUF - g_cap_len < radio::CAPTURE_LINE) { g_cap_lost++; return; }
  int n = radio::capture_line(g_d->cap + g_cap_len, CAP_BUF - g_cap_len, radio::epoch_now(), ev.rssi, ev.snr, ev.raw,
                              ev.raw_len);
  if (!n) return;
  if (!g_cap_len) g_cap_ms = radio::clock_ms();
  g_cap_len += n;
  g_cap_frames++;
}

// ---------------------------------------------------------------- names
void station_name(const uint8_t* id, int len, bool relay, char* out, size_t n) {
  if (hash_name(id, len > 32 ? 32 : len, relay, out, n)) return;
  char hex[9] = "";
  for (int i = 0; i < len && i < 4; i++) snprintf(hex + 2 * i, 3, "%02X", id[i]);
  snprintf(out, n, "Relais %s", hex);
}

void report_name(const uint8_t* id, int len, char* out, size_t n) {
  if (!hash_name(id, len, len < 4 || len == 32, out, n)) out[0] = 0;   // 4 bytes: an advert's author, any type
}

void open_node(const uint8_t* id, int len) {
  mesh_api::Contact c;
  if (!mesh_api::contact_find(id, len, c)) { ui::toast("Pas encore dans vos contacts.", ui::Toast::Info); return; }
  char arg[72] = "key:";
  for (int i = 0; i < 32; i++) snprintf(arg + 4 + 2 * i, 3, "%02x", c.pub_key[i]);
  ui::open("nodes", arg);
}

// ---------------------------------------------------------------- scan
void chip_cb(lv_event_t*) { start_scan(); }
void scan_btn_cb(lv_event_t*) { start_scan(); }
void hit_cb(lv_event_t* e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < g_d->scan.n) open_node(g_d->scan.hit[i].key, 32);
}

void fill_scan() {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  bool had = f && lv_obj_get_parent(f) == w.list;
  lv_obj_clean(w.list);
  const radio::Scan& s = g_d->scan;
  w.shown = s.n;
  for (int i = 0; i < s.n; i++) {
    const radio::ScanHit& h = s.hit[i];
    char name[48], det[112], val[24], a[12], b[12], c[12];
    station_name(h.key, 32, true, name, sizeof name);
    int n = snprintf(det, sizeof det, "vous entend %s · reçu %s dB", dec(a, sizeof a, h.there, 1), dec(b, sizeof b, h.here, 1));
    if (h.rssi) n += snprintf(det + n, sizeof det - n, " · %d dBm", h.rssi);
    const radio::ScanHit* old = g_d->prev.find(h.key);
    if (old && fabsf(h.weakest() - old->weakest()) >= 1)
      snprintf(det + n, sizeof det - n, " · %s%s", h.weakest() > old->weakest() ? "+" : "",
               dec(c, sizeof c, h.weakest() - old->weakest(), 0));
    snprintf(val, sizeof val, "%s dB", dec(a, sizeof a, h.weakest(), 1));
    focusable(ui::row(w.list, ui::icon::TOWER, name, det, val, hit_cb, (void*)(intptr_t)i));
  }
  if (!s.n && !g_scanning) {
    lv_obj_t* es = ui::empty_state(w.list, ui::icon::TOWER, g_scanned ? "Aucun répéteur n'a répondu" : "Qui vous entend ?",
                                   g_scanned ? "Montez, sortez ou approchez d'une fenêtre, puis recommencez."
                                             : "Une requête à un saut : chaque répéteur proche répond avec ce qu'il a mesuré.");
    focusable(ui::button(es, "Scanner", true, scan_btn_cb, nullptr));
  }
  if (had && lv_obj_get_child_count(w.list) && s.n) lv_group_focus_obj(lv_obj_get_child(w.list, 0));
}

void refresh_scan() {
  char b[96], ago[24];
  uint32_t age = radio::clock_ms() - g_scan_ms;
  if (g_scanning) snprintf(b, sizeof b, "Écoute des réponses… %u s", (unsigned)((SCAN_MS - (age < SCAN_MS ? age : SCAN_MS)) / 1000));
  else if (g_scanned) {
    fmt_ago(ago, sizeof ago, age / 1000);
    snprintf(b, sizeof b, "%d répéteur%s · %s · classés par le sens le plus faible", g_d->scan.n, g_d->scan.n > 1 ? "s" : "", ago);
    if (!g_d->scan.n) snprintf(b, sizeof b, "Dernier scan %s", ago);
  } else snprintf(b, sizeof b, "Aucun scan depuis le démarrage");
  lv_label_set_text(w.status, b);
  lv_label_set_text(w.chip_l, g_scanning ? "Écoute…" : "Scanner");
  if (w.shown != g_d->scan.n || w.was_scanning != g_scanning) fill_scan();
  w.was_scanning = g_scanning;
}

// ---------------------------------------------------------------- neighbours
void neigh_cb(lv_event_t* e) {
  g_one = (int)(intptr_t)lv_event_get_user_data(e);
  go(P_NEIGH_ONE);
}

void neigh_detail(const radio::Neighbour& x, char* out, size_t n) {
  char a[12], ago[24];
  fmt_ago(ago, sizeof ago, (radio::clock_ms() - x.last_ms) / 1000);
  snprintf(out, n, "%u trame%s · moy. %s dB · %s", (unsigned)x.count, x.count > 1 ? "s" : "", dec(a, sizeof a, x.mean(), 1), ago);
}

// The last SNR values as a line, -20..15 dB. Painted black with the row when focused.
void sparkline(lv_obj_t* row, int k, const radio::Neighbour& x) {
  lv_point_precise_t* pts = g_d->spark[k];
  constexpr int W = 56, H = 22;
  for (int i = 0; i < x.filled; i++) {
    float s = fminf(fmaxf(x.sample(i), -20), 15);
    pts[i] = {(lv_value_precise_t)(W - (x.filled - 1 - i) * W / (radio::Neighbour::HIST - 1)),
                 (lv_value_precise_t)(H - 1 - (s + 20) * (H - 2) / 35)};
  }
  lv_obj_t* l = lv_line_create(row);
  lv_line_set_points(l, pts, x.filled);
  lv_obj_set_size(l, W + 2, H);
  lv_obj_set_style_line_width(l, 1, 0);
  lv_obj_set_style_line_color(l, ui::color::info, 0);
  lv_obj_set_style_line_color(l, ui::color::on_accent, LV_STATE_USER_1);
  if (lv_obj_has_state(row, LV_STATE_FOCUSED)) lv_obj_add_state(l, LV_STATE_USER_1);   // added after the paint
}

void build_neigh(lv_obj_t* root) {
  int total = g_d->nb.count();
  char b[32];
  snprintf(b, sizeof b, "%d entendu%s", total, total > 1 ? "s" : "");
  ui::header(root, "Voisins", b);
  w.list = ui::column(root);
  w.nrows = g_d->nb.ranked(w.row_idx, NEIGH_ROWS);
  for (int k = 0; k < w.nrows; k++) {
    const radio::Neighbour& x = g_d->nb.e[w.row_idx[k]];
    char name[48], det[96];
    station_name(x.id, x.id_len, x.id_len < 4, name, sizeof name);
    neigh_detail(x, det, sizeof det);
    w.rows[k] = ui::row(w.list, nullptr, name, det, nullptr, neigh_cb, (void*)(intptr_t)w.row_idx[k]);
    sparkline(w.rows[k], k, x);
    focusable(w.rows[k]);
  }
  if (!w.nrows)
    ui::empty_state(w.list, LV_SYMBOL_AUDIO, "Aucun voisin pour l'instant",
                    "Les relais dont les trames arrivent ici s'affichent, sans rien émettre.");
}

lv_obj_t* make_chart(lv_obj_t* parent, int height, int points, int lo, int hi) {
  lv_obj_t* c = lv_chart_create(parent);
  lv_obj_set_size(c, lv_pct(100), height);
  lv_obj_set_style_bg_color(c, ui::color::surface, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_radius(c, 8, 0);
  lv_obj_set_style_pad_all(c, 6, 0);
  lv_obj_set_style_line_color(c, ui::color::surface2, LV_PART_MAIN);
  lv_obj_set_style_line_width(c, 2, LV_PART_ITEMS);
  lv_obj_set_style_size(c, 3, 3, LV_PART_INDICATOR);
  lv_chart_set_type(c, LV_CHART_TYPE_LINE);
  lv_chart_set_div_line_count(c, 3, 0);
  lv_chart_set_point_count(c, points);
  lv_chart_set_range(c, LV_CHART_AXIS_PRIMARY_Y, lo, hi);
  return c;
}

void one_btn_cb(lv_event_t*) {
  const radio::Neighbour& x = g_d->nb.e[g_one];
  open_node(x.id, x.id_len);
}

void build_neigh_one(lv_obj_t* root) {
  const radio::Neighbour& x = g_d->nb.e[g_one];
  char name[48], b[96], a[12], c[12], d[12];
  station_name(x.id, x.id_len, x.id_len < 4, name, sizeof name);
  ui::header(root, name);
  lv_obj_t* col = ui::reader(root);
  neigh_detail(x, b, sizeof b);
  text(col, b, ui::font_small, ui::color::text_dim);
  snprintf(b, sizeof b, "SNR des %d dernières trames (dB)", x.filled);
  text(col, b, ui::font_small, ui::color::text_faint);
  lv_obj_t* ch = make_chart(col, 64, radio::Neighbour::HIST, -20, 15);
  lv_chart_series_t* s = lv_chart_add_series(ch, ui::color::info, LV_CHART_AXIS_PRIMARY_Y);
  for (int i = 0; i < radio::Neighbour::HIST; i++) {
    int k = i - (radio::Neighbour::HIST - x.filled);
    lv_chart_set_value_by_id(ch, s, i, k < 0 ? LV_CHART_POINT_NONE : (int32_t)lroundf(x.sample(k)));
  }
  snprintf(b, sizeof b, "dernier %s · meilleur %s · RSSI %s dBm", dec(a, sizeof a, x.last, 1), dec(c, sizeof c, x.best, 1),
           dec(d, sizeof d, x.rssi, 0));
  text(col, b, ui::font_small, ui::color::text);
  if (x.id_len == 1)
    text(col, "Empreinte d'un seul octet : plusieurs relais peuvent la partager.", ui::font_small, ui::color::text_faint);
  lv_obj_t* bar = ui::action_bar(root);
  ui::button(bar, "Fiche du nœud", true, one_btn_cb, nullptr);
}

// ---------------------------------------------------------------- 24 h
void tabs_cb(lv_event_t* e) {
  g_metric = ui::tabs_active((lv_obj_t*)lv_event_get_target(e));
  refresh(P_DAY);
}

void refresh_day() {
  static const int lo[] = {0, -130, -130, -20}, hi[] = {0, -80, -40, 15};
  uint32_t now = radio::clock_ms();
  radio::DayStats st = g_d->day.stats(now);
  // load is in tenths of a percent, scaled to the busiest quarter (at least 5 %)
  int top = (int)ceilf(st.load_peak * 10);
  lv_chart_set_range(w.chart, LV_CHART_AXIS_PRIMARY_Y, lo[g_metric], g_metric ? hi[g_metric] : top < 50 ? 50 : top);
  float mn = 0, mx = 0, sum = 0;
  int n = 0;
  for (int i = 0; i < radio::Day::SLOTS; i++) {
    radio::DayPoint p = g_d->day.at(now, i);
    bool has = g_metric == 0 ? p.seen : g_metric == 1 ? p.has_noise : p.has_rx;
    float v = g_metric == 0 ? p.load_pct : g_metric == 1 ? p.noise : g_metric == 2 ? p.rssi : p.snr;
    lv_chart_set_value_by_id(w.chart, w.series, i, has ? (int32_t)lroundf(g_metric ? v : v * 10) : LV_CHART_POINT_NONE);
    if (!has) continue;
    if (!n || v < mn) mn = v;
    if (!n || v > mx) mx = v;
    sum += v;
    n++;
  }
  lv_chart_refresh(w.chart);
  char b[128], a[12], c[12], d[12];
  static const char* const unit[] = {"%", "dBm", "dBm", "dB"};
  int places = g_metric == 1 || g_metric == 2 ? 0 : 1;   // whole dBm
  if (n) snprintf(b, sizeof b, "min %s · moy. %s · max %s %s", dec(a, sizeof a, mn, places), dec(c, sizeof c, sum / n, places),
                  dec(d, sizeof d, mx, places), unit[g_metric]);
  else snprintf(b, sizeof b, g_metric == 1 ? "La radio n'a pas encore mesuré son bruit." : "Rien reçu sur la période.");
  if (g_metric == 0 && st.load_peak > 0) {
    size_t len = strlen(b);
    uint32_t e = radio::epoch_now();
    if (e > 1700000000) {
      time_t t = e - (uint32_t)st.peak_ago * 900;
      struct tm tm;
      localtime_r(&t, &tm);
      snprintf(b + len, sizeof b - len, " · pic vers %02d:%02d", tm.tm_hour, tm.tm_min / 15 * 15);
    } else {
      snprintf(b + len, sizeof b - len, " · pic il y a %d h %02d", st.peak_ago / 4, st.peak_ago % 4 * 15);
    }
  }
  lv_label_set_text(w.stats, b);
}

void build_day(lv_obj_t* root) {
  char b[32];
  int slots = g_d->day.stats(radio::clock_ms()).slots;
  if (slots >= radio::Day::SLOTS) snprintf(b, sizeof b, "24 h");
  else snprintf(b, sizeof b, "%d h %02d d'écoute", slots / 4, slots % 4 * 15);
  ui::header(root, "Canal", b);
  lv_obj_t* col = scroll_col(root, 8, 6);
  static const char* const names[] = {"Charge", "Bruit", "RSSI", "SNR"};
  w.tabs = ui::tabs(col, names, 4, g_metric, tabs_cb, nullptr);
  w.chart = make_chart(col, 76, radio::Day::SLOTS, 0, 50);
  lv_obj_set_style_size(w.chart, 2, 2, LV_PART_INDICATOR);
  w.series = lv_chart_add_series(w.chart, ui::color::accent, LV_CHART_AXIS_PRIMARY_Y);
  lv_obj_t* axis = hstack(col, 0);
  lv_obj_set_flex_grow(text(axis, "il y a 24 h", ui::font_small, ui::color::text_faint), 1);
  text(axis, "maintenant", ui::font_small, ui::color::text_faint);
  w.stats = text(col, "", ui::font_small, ui::color::text);
  lv_group_focus_obj(w.tabs);
}

// ---------------------------------------------------------------- report
radio::ReportInfo info() {
  static mesh_api::SelfInfo me;
  me = mesh_api::self();
  mesh_api::RadioStats r = mesh_api::radio();
  radio::ReportInfo in{};
  in.node = me.name;
  in.key = me.pub_key;
  in.epoch = radio::epoch_now();
  gps::Fix fx = gps::fix();
  in.has_pos = fx.valid;
  in.lat = fx.lat;
  in.lon = fx.lon;
  in.freq_mhz = r.freq_mhz;
  in.bw_khz = r.bw_khz;
  in.sf = r.sf;
  in.cr = r.cr;
  in.tx_dbm = r.tx_power_dbm;
  in.uptime_s = radio::clock_ms() / 1000;
  in.frames = frames_heard();
  in.duty_pct = radio::tx_duty_pct();
  LinkResult l;
  if (link_result(l)) { in.link_name = l.name; in.link_sent = l.sent; in.link_ok = l.ok; }
  return in;
}

void save_cb(lv_event_t*) {
  if (!storage::mounted() && !storage::begin()) { ui::toast("Aucune carte SD dans l'appareil.", ui::Toast::Warn); return; }
  char when[24], path[64];
  if (!stamp(when, sizeof when, "%Y%m%d-%H%M%S")) snprintf(when, sizeof when, "t%u", (unsigned)(radio::clock_ms() / 1000));
  snprintf(path, sizeof path, "/reports/releve-%s.json", when);
  std::string j = radio::report_json(info(), g_d->scan, g_d->nb, g_d->day, radio::clock_ms(), report_name);
  if (storage::write(path, j.data(), j.size())) {
    char msg[96];
    snprintf(msg, sizeof msg, "Enregistré : %s", path);
    ui::toast(msg, ui::Toast::Ok);
  } else {
    ui::toast("Écriture sur la carte impossible.", ui::Toast::Error);
  }
}

char g_msg[134];          // what the confirm dialog shows is what is sent
uint8_t g_share_idx[8];   // channel slots behind the menu entries
char g_share_name[8][32];

void message() {
  uint32_t now = radio::clock_ms();
  char best[48] = "";
  if (g_d->scan.n) report_name(g_d->scan.hit[0].key, 32, best, sizeof best);
  // the channel adds "name: " in front, within MeshCore's 160 bytes; a longer text would be cut on air
  size_t room = 159 - strlen(mesh_api::self().name);
  radio::report_message(g_msg, room < sizeof g_msg ? room : sizeof g_msg, g_d->scan, best, g_d->nb.count(),
                        g_d->day.stats(now));
}

void send_cb(bool yes, void* ctx) {
  if (!yes) return;
  if (mesh_api::send_channel((uint8_t)(intptr_t)ctx, g_msg)) ui::toast("Relevé envoyé sur le canal.", ui::Toast::Ok);
  else ui::toast("Envoi impossible, réessayez.", ui::Toast::Error);
}

void channel_cb(int i, void*) {
  if (i < 0) return;
  char title[48];
  snprintf(title, sizeof title, "Envoyer sur %s ?", g_share_name[i]);
  ui::confirm(title, g_msg, "Envoyer", send_cb, (void*)(intptr_t)g_share_idx[i]);
}

void share_cb(lv_event_t*) {
  ui::MenuItem items[8];
  int n = 0;
  for (int i = 0; i < mesh_api::channel_count() && n < 8; i++) {
    mesh_api::Channel c;
    if (!mesh_api::channel_at(i, c)) continue;
    g_share_idx[n] = c.idx;
    snprintf(g_share_name[n], sizeof g_share_name[n], "%s", c.name);
    items[n] = {ui::icon::HASH, g_share_name[n], false};
    n++;
  }
  if (!n) { ui::toast("Aucun canal configuré.", ui::Toast::Warn); return; }
  message();
  ui::menu("Partager sur un canal", items, n, channel_cb, nullptr);
}

void qr_open_cb(lv_event_t*) { go(P_QR); }

void build_report(lv_obj_t* root) {
  ui::header(root, "Rapport");
  lv_obj_t* col = ui::reader(root);
  uint32_t now = radio::clock_ms();
  radio::DayStats st = g_d->day.stats(now);
  mesh_api::RadioStats r = mesh_api::radio();
  char b[128], name[48], a[12], c[12];
  auto line = [&](const char* key, const char* val) { ui::kv_row(col, key, val); };
  snprintf(b, sizeof b, "%s MHz · SF%u · %d dBm", dec(a, sizeof a, r.freq_mhz, 3), r.sf, r.tx_power_dbm);
  line("Radio", b);
  snprintf(b, sizeof b, "%u trames · %d h %02d", (unsigned)frames_heard(), st.slots / 4, st.slots % 4 * 15);
  line("Écoute", b);
  snprintf(b, sizeof b, "moy. %s %% · pic %s %%", dec(a, sizeof a, st.load_avg, 1), dec(c, sizeof c, st.load_peak, 1));
  line("Canal", b);
  if (st.noise_avg) snprintf(b, sizeof b, "%d dBm (%d à %d)", st.noise_avg, st.noise_min, st.noise_max);
  else snprintf(b, sizeof b, "pas encore mesuré");
  line("Bruit", b);
  LinkResult l;
  if (link_result(l)) {
    snprintf(b, sizeof b, "%d/%d · %s", l.ok, l.sent, l.name);
    line("Test de lien", b);
  }

  ui::section(col, "Répéteurs qui vous entendent");
  if (!g_d->scan.n) text(col, g_scanned ? "Aucune réponse au dernier scan." : "Lancez d'abord « Qui m'entend ».",
                         ui::font_small, ui::color::text_dim);
  for (int i = 0; i < g_d->scan.n && i < 5; i++) {
    const radio::ScanHit& h = g_d->scan.hit[i];
    station_name(h.key, 32, true, name, sizeof name);
    snprintf(b, sizeof b, "%s / %s dB", dec(a, sizeof a, h.there, 1), dec(c, sizeof c, h.here, 1));
    ui::kv_row(col, name, b);
  }
  ui::section(col, "Voisins les plus entendus");
  int idx[5], n = g_d->nb.ranked(idx, 5);
  if (!n) text(col, "Aucun pour l'instant.", ui::font_small, ui::color::text_dim);
  for (int i = 0; i < n; i++) {
    const radio::Neighbour& x = g_d->nb.e[idx[i]];
    station_name(x.id, x.id_len, x.id_len < 4, name, sizeof name);
    snprintf(b, sizeof b, "%u · %s dB", (unsigned)x.count, dec(a, sizeof a, x.mean(), 1));
    ui::kv_row(col, name, b);
  }
  lv_obj_t* bar = ui::action_bar(root);
  ui::button(bar, "Carte SD", false, save_cb, nullptr);
  ui::button(bar, "Partager", true, share_cb, nullptr);
  ui::button(bar, "QR", false, qr_open_cb, nullptr);
}

// ---------------------------------------------------------------- QR
int g_qr_tab;

void fill_qr() {
  lv_obj_clean(w.qr_box);
  char url[200];
  bool best = g_qr_tab == 1 && g_d->scan.n;
  // routes of the site: #heard?node=<key> (who receives me), #node=<key> (a repeater's sheet)
  int n = snprintf(url, sizeof url, best ? "%s/#node=" : "%s/#heard?node=", net::api_base());
  mesh_api::SelfInfo me = mesh_api::self();
  const uint8_t* key = best ? g_d->scan.hit[0].key : me.pub_key;
  for (int i = 0; i < (best ? 32 : 8) && n + 3 < (int)sizeof url; i++) n += snprintf(url + n, sizeof url - n, "%02x", key[i]);
  ui::qr(w.qr_box, url, 126);
  lv_label_set_text(w.qr_hint, best ? "La fiche du répéteur qui vous entend le mieux."
                                    : "Qui reçoit vos messages, vu par les observateurs.");
}

void qr_tabs_cb(lv_event_t* e) {
  g_qr_tab = ui::tabs_active((lv_obj_t*)lv_event_get_target(e));
  fill_qr();
}

void build_qr(lv_obj_t* root) {
  ui::header(root, "bemeshlink.app");
  lv_obj_t* col = scroll_col(root, 4, 4);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  static const char* const names[] = {"Mon nœud", "Meilleur répéteur"};
  if (!g_d->scan.n) g_qr_tab = 0;
  w.tabs = ui::tabs(col, names, g_d->scan.n ? 2 : 1, g_qr_tab, qr_tabs_cb, nullptr);
  w.qr_box = plain(col);
  lv_obj_set_size(w.qr_box, 126, 126);
  w.qr_hint = text(col, "", ui::font_small, ui::color::text_dim);
  fill_qr();
  lv_group_focus_obj(w.tabs);
}
}  // namespace

// ---------------------------------------------------------------- public
void boot() {
  g_d = new (std::nothrow) Data();
  power::at_off([] { if (g_d) flush(); });   // up to 5 s of capture still in RAM
}

void on_event(const mesh_api::Event& ev) {
  if (!g_d || !ev.raw) return;
  uint32_t now = radio::clock_ms();
  if (ev.type == mesh_api::EV_CONTROL && g_scanning) {
    wd::DiscAnswer a;
    if (!wd::parse_disc_answer(ev.raw, ev.raw_len, a) || a.tag != g_tag) return;
    float rssi = ev.rssi ? ev.rssi : mesh_api::radio().last_rssi;   // the device reports it through the radio
    g_d->scan.add(a.pub_key, ev.snr, a.remote_snr, (int16_t)rssi);
    return;
  }
  if (ev.type != mesh_api::EV_RX_RAW || ev.raw_len < 2) return;
  mesh_api::RadioStats r = mesh_api::radio();
  sample(now);
  g_d->day.rx(now, ev.rssi, ev.snr, radio::meshcore_airtime_ms(ev.raw_len, r.sf, r.bw_khz, r.cr));
  uint8_t id[4];
  int n = maplive::heard_from(ev.raw, ev.raw_len, id);
  if (n) g_d->nb.note(id, n, ev.snr, ev.rssi, now);
  capture(ev);
}

void bg() {
  if (!g_d) return;
  uint32_t now = radio::clock_ms();
  sample(now);
  if (g_scanning && now - g_scan_ms >= SCAN_MS) g_scanning = false;
  if (g_cap_len && (!g_capture || g_cap_len >= CAP_BUF / 2 || now - g_cap_ms >= 5000)) flush();
}

void start_scan() {
  if (!g_d || g_scanning) return;
  uint32_t now = radio::clock_ms();
  if (g_scanned && now - g_scan_ms < SCAN_GAP_MS) {
    char b[64];
    snprintf(b, sizeof b, "Patientez %u s avant de recommencer.", (unsigned)((SCAN_GAP_MS - (now - g_scan_ms)) / 1000 + 1));
    ui::toast(b, ui::Toast::Info);
    return;
  }
  uint8_t req[wd::DISC_REQ_LEN];
  g_tag = (g_tag + now) * 2654435761u + 1;   // only has to differ from other requests on the air
  wd::disc_request(g_tag, req);
  if (!radio::send_discovery(req, sizeof req)) { ui::toast("Envoi impossible, réessayez.", ui::Toast::Error); return; }
  if (g_d->scan.n) g_d->prev = g_d->scan;
  g_d->scan.n = 0;
  g_scanned = g_scanning = true;
  g_scan_ms = now;
}

bool capturing() { return g_capture; }

void set_capture(bool on) {
  if (!g_d) return;
  if (!on) { flush(); g_capture = false; return; }
  if (!storage::mounted() && !storage::begin()) { ui::toast("Aucune carte SD dans l'appareil.", ui::Toast::Warn); return; }
  g_cap_frames = g_cap_lost = 0;
  g_cap_len = 0;
  g_capture = true;
}

void summary(Page p, char* value, size_t vn, char* detail, size_t dn) {
  value[0] = detail[0] = 0;
  if (!g_d) return;
  uint32_t now = radio::clock_ms();
  char a[12];
  switch (p) {
    case P_SCAN:
      if (g_scanning) snprintf(detail, dn, "Écoute des réponses…");
      else if (!g_scanned) snprintf(detail, dn, "Scanner les répéteurs proches");
      else {
        snprintf(value, vn, "%d", g_d->scan.n);
        fmt_ago(a, sizeof a, (now - g_scan_ms) / 1000);
        snprintf(detail, dn, "Dernier scan %s", a);
      }
      break;
    case P_NEIGH: {
      int idx[1];
      snprintf(value, vn, "%d", g_d->nb.count());
      if (g_d->nb.ranked(idx, 1)) {
        const radio::Neighbour& x = g_d->nb.e[idx[0]];
        station_name(x.id, x.id_len, x.id_len < 4, detail, dn);
      } else snprintf(detail, dn, "Écoute passive");
      break;
    }
    case P_DAY: {
      radio::DayStats st = g_d->day.stats(now);
      snprintf(value, vn, "%s %%", dec(a, sizeof a, st.load_avg, 1));
      snprintf(detail, dn, "Charge et bruit sur 24 h");
      break;
    }
    case P_REPORT:
      snprintf(detail, dn, "Carte SD, canal ou QR");
      break;
    case P_PACKETS:   // the capture switch
      if (g_capture) snprintf(detail, dn, "%u trame%s · %s", (unsigned)g_cap_frames, g_cap_frames > 1 ? "s" : "",
                              g_cap_lost ? "certaines perdues" : "dans /captures");
      else snprintf(detail, dn, "Fichier CSV dans /captures");
      break;
    default: break;
  }
}

void build(Page p, lv_obj_t* root) {
  memset(&w, 0, sizeof w);
  if (!g_d) return;
  switch (p) {
    case P_SCAN: {
      lv_obj_t* h = ui::header(root, "Qui m'entend");
      w.chip_l = lv_obj_get_child(chip(h, "Scanner", chip_cb), 0);
      w.status = text(root, "", ui::font_small, ui::color::text_faint);
      lv_obj_set_style_pad_hor(w.status, ui::PAD, 0);
      lv_obj_set_style_pad_top(w.status, 4, 0);
      w.list = ui::column(root);
      w.shown = -1;
      w.was_scanning = g_scanning;
      break;
    }
    case P_NEIGH: build_neigh(root); break;
    case P_NEIGH_ONE: build_neigh_one(root); break;
    case P_DAY: build_day(root); break;
    case P_REPORT: build_report(root); break;
    case P_QR: build_qr(root); break;
    default: break;
  }
}

void refresh(Page p) {
  if (!g_d) return;
  if (p == P_SCAN) refresh_scan();
  else if (p == P_DAY) refresh_day();
  else if (p == P_NEIGH) {
    if (!w.nrows && g_d->nb.count()) { go(P_NEIGH); return; }
    for (int k = 0; k < w.nrows; k++) {
      char det[96];
      neigh_detail(g_d->nb.e[w.row_idx[k]], det, sizeof det);
      ui::row_set_detail(w.rows[k], det);
    }
  }
}

void leave() { memset(&w, 0, sizeof w); }
}  // namespace survey
