// Wardrive: maps who hears this T-Deck while driving or walking, for bemeshlink.app's coverage model.
// Views in one screen: live (default), results (per ping), repeaters (per relay, whole session), the
// end-of-session summary, settings and the coverage map QR. The session itself lives in wd_session.cpp and
// keeps running from bg_loop when the user leaves.
#include "ui/ui.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "wd_session.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace {

enum class View { Live, Results, Settings, Repeaters, Summary, Qr };
constexpr const char* MAP_URL = "https://bemeshlink.app/#wardrive";   // the public coverage map
View g_view = View::Live;
lv_obj_t* g_root;
lv_timer_t* g_timer;
uint32_t g_seen = ~0u, g_last_tick, g_results_newest;
uint32_t newest();

// live view widgets
lv_obj_t *g_queue_lbl, *g_dot, *g_title, *g_detail;
lv_obj_t *g_stat[4];
lv_obj_t *g_card_cap, *g_card_body, *g_card_glyph;
lv_obj_t *g_actions;
bool g_actions_running;
// settings view rows whose value changes
lv_obj_t *g_set_dist, *g_set_every, *g_set_priv, *g_set_home, *g_set_send;
// repeaters view: one row per repeater (user data = its index), rebuilt when a new one appears
lv_obj_t* g_rep_rows[64];
int g_rep_n, g_rep_order[64];
int g_rep_kept;     // rows of the previous build that keep their place: a new repeater goes below
int g_rep_return;   // repeater index + 1 whose map was opened: back from the map lands on its row
uint32_t g_rep_pings;
lv_obj_t* g_sum_upload;   // summary: the upload state keeps changing after the stop

void build();

// ---------------------------------------------------------------- formatting
void set_text(lv_obj_t* l, const char* s) {
  if (l && strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t c, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c, 0);
  lv_label_set_text(l, text);
  return l;
}

void comma(char* s) { for (; *s; s++) if (*s == '.') *s = ','; }   // French decimals

void fmt_snr(float snr, char* out, size_t n) {
  snprintf(out, n, "%+.1f dB", snr);
  comma(out);
}

void fmt_dist(float m, char* out, size_t n) {
  if (m < 1000) snprintf(out, n, "%d m", (int)(m + 0.5f));
  else { snprintf(out, n, m < 9950 ? "%.1f km" : "%.0f km", m / 1000); comma(out); }
}

void fmt_wait(uint32_t s, char* out, size_t n) {
  if (s < 60) snprintf(out, n, "%u s", (unsigned)s);
  else if (s % 60 == 0) snprintf(out, n, "%u min", (unsigned)(s / 60));
  else snprintf(out, n, "%u min %02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

void fmt_clock(uint32_t ts, char* out, size_t n) {
  time_t t = ts;
  struct tm tm;
  localtime_r(&t, &tm);
  snprintf(out, n, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
}

void fmt_duration(uint32_t s, char* out, size_t n) {
  if (s < 60) snprintf(out, n, "%u s", (unsigned)s);
  else if (s < 3600) snprintf(out, n, "%u min", (unsigned)(s / 60));
  else snprintf(out, n, "%u h %02u", (unsigned)(s / 3600), (unsigned)(s % 3600 / 60));
}

// A repeater's name from the contacts (by key prefix), else its hex id in capitals.
void repeater_name(const char* id, const uint8_t* key, int key_len, char* out, size_t n) {
  mesh_api::Contact c;
  if (wds::find_contact(id, key, key_len, c)) snprintf(out, n, "%s", c.name);
  else {
    snprintf(out, n, "Relais %s", id);
    for (char* p = out + 7; *p; p++) if (*p >= 'a' && *p <= 'f') *p -= 32;
  }
}
void repeater_name(const wd::Heard& h, char* out, size_t n) { repeater_name(h.id, h.key, h.disc ? 32 : 0, out, n); }
void repeater_name(const wds::Repeater& r, char* out, size_t n) { repeater_name(r.id, r.key, r.key_len, out, n); }

// The session's best repeater: best SNR here, else the one that heard most pings. -1 = nobody heard us.
int best_repeater() {
  int best = -1;
  for (int i = 0; i < wds::repeater_count(); i++) {
    const wds::Repeater &r = wds::repeater(i), *b = best < 0 ? nullptr : &wds::repeater(best);
    if (!b || (r.has_snr && (!b->has_snr || r.snr > b->snr)) || (!r.has_snr && !b->has_snr && r.heard > b->heard)) best = i;
  }
  return best;
}

// "BE-BRU-Atomium RPT +7,2 dB"
void best_line(char* out, size_t n) {
  int i = best_repeater();
  if (i < 0) { out[0] = 0; return; }
  const wds::Repeater& r = wds::repeater(i);
  char name[40], snr[16] = "";
  repeater_name(r, name, sizeof name);
  if (r.has_snr) { snr[0] = ' '; fmt_snr(r.snr, snr + 1, sizeof snr - 1); }
  snprintf(out, n, "%s%s", name, snr);
}

void upload_line(char* b, size_t n) {
  wds::Queue q = wds::queue();
  if (q.busy) snprintf(b, n, "Envoi en cours…");
  else if (!q.items) snprintf(b, n, q.uploaded ? "Tout est envoyé (%u)" : "Rien en attente", (unsigned)q.uploaded);
  else if (!q.online) snprintf(b, n, "%u en attente · pas de Wi-Fi", (unsigned)q.items);
  else if (q.retry_in_s) snprintf(b, n, "%u en attente · nouvel essai dans %u s", (unsigned)q.items, (unsigned)q.retry_in_s);
  else snprintf(b, n, "%u en attente", (unsigned)q.items);
}

bool after_session() { return !wds::running() && wds::stats().ended && wds::stats().started; }

// "Atomium +7,2 dB · Flagey -3,5 dB · Relais C7", one entry per repeater, best SNR first.
void heard_line(const wds::Result& r, char* out, size_t n) {
  out[0] = 0;
  bool used[wd::MAX_HEARD] = {};
  for (int k = 0; k < r.n; k++) {
    int best = -1;
    for (int i = 0; i < r.n; i++) {
      if (used[i]) continue;
      bool dup = false;   // an echo and a discovery answer from the same repeater: show once
      for (int j = 0; j < r.n && !dup; j++) dup = used[j] && wd::same_heard(r.heard[i], r.heard[j]);
      if (dup) { used[i] = true; continue; }
      if (best < 0 || (r.heard[i].has_snr && (!r.heard[best].has_snr || r.heard[i].snr > r.heard[best].snr))) best = i;
    }
    if (best < 0) break;
    used[best] = true;
    char name[40], snr[16] = "";
    repeater_name(r.heard[best], name, sizeof name);
    if (r.heard[best].has_snr) { snr[0] = ' '; fmt_snr(r.heard[best].snr, snr + 1, sizeof snr - 1); }
    size_t l = strlen(out);
    snprintf(out + l, n - l, "%s%s%s", l ? "  ·  " : "", name, snr);
  }
}

// ---------------------------------------------------------------- live view
void refresh_live() {
  char t[96], d[128], b[64];
  const wds::Stats& st = wds::stats();
  wds::Queue q = wds::queue();
  wds::Phase ph = wds::phase();
  lv_color_t dot = ui::color::text_faint;

  // upload state, quiet, in the header
  if (q.busy) snprintf(b, sizeof b, "Envoi…");
  else if (q.items && !q.online) snprintf(b, sizeof b, "Hors ligne · %u", (unsigned)q.items);
  else if (q.items) snprintf(b, sizeof b, "%u en attente", (unsigned)q.items);
  else if (q.uploaded) snprintf(b, sizeof b, "Synchronisé");
  else b[0] = 0;
  set_text(g_queue_lbl, b);

  switch (ph) {
    case wds::Phase::Off:
      if (st.ended) {
        snprintf(t, sizeof t, "Session terminée");
        snprintf(d, sizeof d, q.items ? "Les mesures partiront dès que le Wi-Fi sera là." : "Merci, la carte de couverture en profitera.");
      } else {
        snprintf(t, sizeof t, "Prêt à cartographier");
        snprintf(d, sizeof d, "Chaque ping montre qui vous entend.");
      }
      break;
    case wds::Phase::WaitFix: {
      gps::Fix f = wds::fix();
      dot = ui::color::warn;
      snprintf(t, sizeof t, "En attente du GPS");
      if (f.valid) snprintf(d, sizeof d, "Position trop imprécise (%u satellites).", f.sats);
      else if (f.sats) snprintf(d, sizeof d, "%u satellites, il en faut 4. Restez à découvert.", f.sats);
      else snprintf(d, sizeof d, "Recherche des satellites. Restez à découvert.");
      break;
    }
    case wds::Phase::Privacy:
      dot = ui::color::info;
      snprintf(t, sizeof t, "Zone privée");
      snprintf(d, sizeof d, "Aucun ping à moins de %u m du domicile.", wds::config().privacy_m);
      break;
    case wds::Phase::Waiting: {
      wd::Verdict v = wds::verdict();
      gps::Fix f = wds::fix();
      char kmh[24] = "";   // the speed tells the GPS follows you, and why the next ping is near or far
      if (wds::moving() && f.speed_kmh >= 2) snprintf(kmh, sizeof kmh, " · %d km/h", (int)(f.speed_kmh + 0.5f));
      dot = ui::color::accent;
      if (wds::skipped() && (v.d == wd::Decision::Move || v.d == wd::Decision::Covered)) {
        dot = ui::color::info;
        snprintf(t, sizeof t, "Zone déjà mesurée");
        fmt_dist((float)v.left_m, b, sizeof b);
        if (v.d == wd::Decision::Move) snprintf(d, sizeof d, "Pas de ping ici, prochain dans %s%s", b, kmh);
        else snprintf(d, sizeof d, "Pas de ping ici, l’air reste libre%s", kmh);
      } else if (v.d == wd::Decision::Cooldown) {
        fmt_wait(v.wait_s, b, sizeof b);
        snprintf(t, sizeof t, "Prochain ping dans %s", b);
        snprintf(d, sizeof d, "Une pause pour ménager le réseau%s", kmh);
      } else if (v.d == wd::Decision::Move) {
        fmt_dist((float)v.left_m, b, sizeof b);
        snprintf(t, sizeof t, "Prochain ping dans %s", b);
        if (v.wait_s) { char w[24]; fmt_wait(v.wait_s, w, sizeof w); snprintf(d, sizeof d, "Ou dans %s si vous avancez%s", w, kmh); }
        else snprintf(d, sizeof d, "Avancez, il partira tout seul%s", kmh);
      } else {
        snprintf(t, sizeof t, "Ping imminent");
        d[0] = 0;
      }
      break;
    }
    case wds::Phase::Pinging:
    case wds::Phase::Discovering: {
      const wds::Result& r = wds::live();
      int u = r.unique();
      dot = u ? ui::color::ok : ui::color::accent;
      bool disc = ph == wds::Phase::Discovering;
      snprintf(t, sizeof t, disc ? "Appel des relais proches" : "Ping envoyé");
      unsigned left = (wds::phase_left_ms() + 999) / 1000;
      if (u) snprintf(d, sizeof d, "%d relais %s · encore %u s", u, u > 1 ? "vous entendent" : "vous entend", left);
      else snprintf(d, sizeof d, "%s · encore %u s", disc ? "En attente de réponses" : "Écoute des relais", left);
      break;
    }
  }
  set_text(g_title, t);
  set_text(g_detail, d);
  lv_obj_set_style_bg_color(g_dot, dot, 0);

  // counters
  bool any = st.started != 0;
  snprintf(b, sizeof b, "%u", (unsigned)st.pings);
  set_text(g_stat[0], any ? b : "-");
  set_text(lv_obj_get_child(lv_obj_get_parent(g_stat[0]), 1), st.pings > 1 ? "pings" : "ping");
  snprintf(b, sizeof b, "%u", (unsigned)st.repeaters);
  set_text(g_stat[1], any ? b : "-");
  fmt_dist(st.dist_m, b, sizeof b);
  set_text(g_stat[2], any ? b : "-");
  if (st.pings) snprintf(b, sizeof b, "%u %%", (unsigned)((st.answered * 100 + st.pings / 2) / st.pings));
  set_text(g_stat[3], st.pings ? b : "");
  lv_obj_t* ratio = lv_obj_get_parent(g_stat[3]);   // no ratio before a first ping
  if (st.pings) lv_obj_remove_flag(ratio, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(ratio, LV_OBJ_FLAG_HIDDEN);
  // "entendus" goes while the figures fill the row (3-digit pings, 2-digit km)
  if (st.pings) {
    lv_obj_t* row = lv_obj_get_parent(ratio);
    lv_obj_t* heard = lv_obj_get_child(ratio, 1);
    lv_obj_update_layout(row);
    lv_area_t a, r;
    lv_obj_get_coords(g_stat[3], &a);   // the figure stays put whether its caption shows or not
    lv_obj_get_coords(row, &r);
    int32_t end = a.x2 + lv_obj_get_style_pad_column(ratio, 0) + lv_text_get_width("entendus", 8, ui::font_small, 0);
    if (end > r.x2 - lv_obj_get_style_pad_right(row, 0)) lv_obj_add_flag(heard, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(heard, LV_OBJ_FLAG_HIDDEN);
  }

  // the ping being heard, else the last one; after a session, its summary
  bool live = ph == wds::Phase::Pinging || ph == wds::Phase::Discovering;
  const wds::Result* r = live ? &wds::live() : wds::history_count() ? &wds::history(0) : nullptr;
  char body[200];
  float best;
  bool glyph = r && !after_session() && r->best_snr(best);
  if (glyph) ui::signal_glyph_set(g_card_glyph, ui::snr_bars(best));
  if (glyph) lv_obj_remove_flag(g_card_glyph, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(g_card_glyph, LV_OBJ_FLAG_HIDDEN);
  if (after_session()) {
    char dur[24], cap[64];
    fmt_duration(st.ended > st.started ? st.ended - st.started : 0, dur, sizeof dur);
    snprintf(t, sizeof t, "Bilan de la session · %s", dur);
    ui::upper_utf8(t, cap, sizeof cap);
    set_text(g_card_cap, cap);
    char line[96];
    best_line(line, sizeof line);
    if (line[0]) snprintf(body, sizeof body, "Meilleur relais : %s · touchez pour le bilan", line);
    else snprintf(body, sizeof body, "Personne ne vous a entendu · touchez pour le bilan");
    set_text(g_card_body, body);
    lv_obj_set_style_text_color(g_card_body, ui::color::text, 0);
  } else if (!r) {
    set_text(g_card_cap, "DERNIER PING");
    char hint[128];
    snprintf(hint, sizeof hint, wds::running() ? "Les relais qui vous entendent s'afficheront ici."
                                               : "Lancez une session et roulez : un ping part tous les %u m.",
             wds::config().dist_m);
    set_text(g_card_body, hint);
    lv_obj_set_style_text_color(g_card_body, ui::color::text_faint, 0);
  } else {
    char clock[16];
    fmt_clock(r->ts, clock, sizeof clock);
    snprintf(t, sizeof t, live ? "PING EN COURS · %s" : "DERNIER PING · %s", clock);
    set_text(g_card_cap, t);
    heard_line(*r, body, sizeof body);
    if (!body[0]) snprintf(body, sizeof body, live ? "Personne pour l'instant." : "Aucun relais ne vous a entendu ici.");
    set_text(g_card_body, body);
    lv_obj_set_style_text_color(g_card_body, r->n ? ui::color::text : ui::color::text_dim, 0);
  }

  if (g_actions_running != wds::running()) build();   // swap Start for Ping / Stop
}

void on_start(lv_event_t*) {
  wds::start();
  build();
}

void on_stop_confirmed(bool yes, void*) {
  if (!yes) return;
  wds::stop();
  g_view = View::Summary;
  if (g_root) build();
}

void on_stop(lv_event_t*) {
  char text[128];
  const wds::Stats& st = wds::stats();
  snprintf(text, sizeof text, "%u ping%s pendant cette session. Les mesures en attente seront envoyées dès que possible.",
           (unsigned)st.pings, st.pings > 1 ? "s" : "");
  ui::confirm("Arrêter la session ?", text, "Arrêter", on_stop_confirmed, nullptr);
}

void on_ping(lv_event_t*) {
  int r = wds::ping_now();
  if (r == 0) return;
  char m[64];
  if (r > 0) snprintf(m, sizeof m, "Encore %d s avant le prochain ping.", r);
  else if (!wds::fix_ok(wds::fix())) snprintf(m, sizeof m, "Pas encore de position GPS.");
  else if (wds::phase() == wds::Phase::Privacy) snprintf(m, sizeof m, "Pas de ping dans la zone privée.");
  else snprintf(m, sizeof m, "Un ping est déjà en cours.");
  ui::toast(m, ui::Toast::Warn);
}

void open_view(View v) {
  g_view = v;
  build();
}

lv_obj_t* stat_cell(lv_obj_t* parent, const char* caption) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(c, 4, 0);
  lv_obj_t* v = label(c, ui::font_title, ui::color::text, "-");
  if (*caption) {
    lv_obj_t* l = label(c, ui::font_small, ui::color::text_dim, caption);
    lv_obj_set_style_pad_bottom(l, 2, 0);   // optical baseline with the larger figure
  }
  return v;
}

lv_obj_t* icon_button(lv_obj_t* parent, const char* sym, lv_event_cb_t cb) {
  lv_obj_t* b = ui::button(parent, sym, false, cb, nullptr);
  lv_obj_set_width(b, 36);
  lv_obj_set_style_pad_hor(b, 0, 0);
  return b;
}

void live_key(lv_event_t* e) {
  uint32_t k = lv_event_get_key(e);
  if ((k == ' ' || k == 'p' || k == 'P') && wds::running()) on_ping(nullptr);
  else if (k == 'r' || k == 'R') open_view(View::Repeaters);
  else if (k == 'm' || k == 'M') ui::open("map", "wardrive");
}

void build_live() {
  lv_obj_t* h = ui::header(g_root, "Wardrive", " ");
  g_queue_lbl = lv_obj_get_child(h, -1);

  lv_obj_t* body = lv_obj_create(g_root);
  lv_obj_remove_style_all(body);
  lv_obj_set_width(body, lv_pct(100));
  lv_obj_set_flex_grow(body, 1);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_hor(body, 10, 0);
  lv_obj_set_style_pad_top(body, 8, 0);
  lv_obj_set_style_pad_bottom(body, 6, 0);
  lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);

  // status: the one thing to read at a glance
  lv_obj_t* hero = lv_obj_create(body);
  lv_obj_remove_style_all(hero);
  lv_obj_set_size(hero, lv_pct(100), LV_SIZE_CONTENT);
  g_dot = lv_obj_create(hero);
  lv_obj_remove_style_all(g_dot);
  lv_obj_set_size(g_dot, 8, 8);
  lv_obj_set_style_radius(g_dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(g_dot, LV_OPA_COVER, 0);
  lv_obj_align(g_dot, LV_ALIGN_TOP_LEFT, 0, 7);
  g_title = label(hero, ui::font_title, ui::color::text, "");
  lv_obj_set_pos(g_title, 16, 0);
  lv_obj_set_width(g_title, lv_pct(95));
  lv_label_set_long_mode(g_title, LV_LABEL_LONG_DOT);
  g_detail = label(hero, ui::font_small, ui::color::text_dim, "");
  lv_obj_set_pos(g_detail, 16, 24);
  lv_obj_set_width(g_detail, lv_pct(95));
  lv_label_set_long_mode(g_detail, LV_LABEL_LONG_DOT);

  // counters
  lv_obj_t* stats = lv_obj_create(body);
  lv_obj_remove_style_all(stats);
  lv_obj_set_size(stats, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(stats, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(stats, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(stats, 7, 0);
  lv_obj_set_style_pad_left(stats, 16, 0);
  lv_obj_set_style_pad_right(stats, 2, 0);
  lv_obj_set_style_pad_top(stats, 2, 0);
  const char* caps[4] = {"pings", "relais", "", "entendus"};   // the distance carries its unit
  for (int i = 0; i < 4; i++) g_stat[i] = stat_cell(stats, caps[i]);
  if (!wds::stats().started) lv_obj_add_flag(stats, LV_OBJ_FLAG_HIDDEN);   // nothing to count yet

  // last ping, tappable for the full results
  lv_obj_t* card = ui::card(body);
  lv_obj_set_style_pad_ver(card, 6, 0);
  lv_obj_set_style_pad_hor(card, 10, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(card, 2, 0);
  lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_border_color(card, ui::color::accent, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_bg_color(card, ui::color::surface2, LV_STATE_PRESSED);
  lv_obj_add_event_cb(card, [](lv_event_t*) { open_view(after_session() ? View::Summary : View::Results); }, LV_EVENT_CLICKED, nullptr);
  lv_group_add_obj(ui::group(), card);
  lv_obj_t* cap = lv_obj_create(card);   // caption, then the best signal of that ping
  lv_obj_remove_style_all(cap);
  lv_obj_set_size(cap, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(cap, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(cap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(cap, 6, 0);
  g_card_cap = label(cap, ui::font_small, ui::color::text_faint, "");
  g_card_glyph = ui::signal_glyph(cap, -1);
  lv_obj_set_style_text_color(g_card_glyph, ui::color::text_dim, 0);
  g_card_body = label(card, ui::font_body, ui::color::text, "");
  // two lines, always: the card keeps its size whatever was heard
  lv_obj_set_size(g_card_body, lv_pct(100), 2 * lv_font_get_line_height(ui::font_body));
  lv_label_set_long_mode(g_card_body, LV_LABEL_LONG_DOT);

  // actions
  g_actions = lv_obj_create(body);
  lv_obj_remove_style_all(g_actions);
  lv_obj_set_size(g_actions, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(g_actions, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(g_actions, 8, 0);
  lv_obj_set_style_pad_all(g_actions, 2, 0);   // room for the focus ring
  g_actions_running = wds::running();
  lv_obj_t* primary;
  if (g_actions_running) {
    primary = ui::button(g_actions, "Pinger", true, on_ping, nullptr);
    ui::button(g_actions, "Arrêter", false, on_stop, nullptr);
  } else {
    primary = ui::button(g_actions, wds::stats().started ? "Nouvelle session" : "Démarrer", true, on_start, nullptr);
  }
  lv_obj_t* spacer = lv_obj_create(g_actions);
  lv_obj_remove_style_all(spacer);
  lv_obj_set_size(spacer, 1, 1);
  lv_obj_set_flex_grow(spacer, 1);
  icon_button(g_actions, LV_SYMBOL_LIST, [](lv_event_t*) { open_view(View::Results); });
  icon_button(g_actions, ui::icon::TOWER, [](lv_event_t*) { open_view(View::Repeaters); });
  icon_button(g_actions, LV_SYMBOL_SETTINGS, [](lv_event_t*) { open_view(View::Settings); });
  // keyboard shortcuts: whatever has the focus, Space or P pings, R lists the repeaters, M shows the trail on the map
  lv_group_t* g = ui::group();
  for (uint32_t i = 0; i < lv_group_get_obj_count(g); i++)
    lv_obj_add_event_cb(lv_group_get_obj_by_index(g, i), live_key, LV_EVENT_KEY, nullptr);
  lv_group_focus_obj(primary);
  refresh_live();
}

// ---------------------------------------------------------------- results view
void on_result(lv_event_t* e) {
  const wds::Result* r = (const wds::Result*)lv_event_get_user_data(e);
  char arg[48];
  snprintf(arg, sizeof arg, "at:%.6f,%.6f", r->lat, r->lon);
  ui::open("map", arg);
}

uint32_t newest() { return wds::history_count() ? wds::history(0).ts + wds::history_count() : 0; }

void build_results() {
  g_results_newest = newest();
  ui::header(g_root, "Résultats");
  lv_obj_t* list = ui::column(g_root);
  if (!wds::history_count()) {
    ui::empty_state(list, LV_SYMBOL_GPS, "Pas encore de ping",
                    wds::running() ? "Le premier part dès que le GPS a une position." : "Démarrez une session pour voir qui vous entend.");
    return;
  }
  lv_obj_t* trail = ui::row(list, ui::icon::ROUTE, "Voir le trajet sur la carte", "Chaque ping, coloré selon qui l’a entendu",
                            nullptr, [](lv_event_t*) { ui::open("map", "wardrive"); }, nullptr);
  lv_obj_add_flag(trail, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  for (int i = 0; i < wds::history_count(); i++) {
    const wds::Result& r = wds::history(i);
    char clock[16], title[64], detail[200];
    fmt_clock(r.ts, clock, sizeof clock);
    int u = r.unique();
    if (u) snprintf(title, sizeof title, "%s  ·  %d relais", clock, u);
    else snprintf(title, sizeof title, "%s  ·  aucun relais", clock);
    heard_line(r, detail, sizeof detail);
    if (!detail[0]) snprintf(detail, sizeof detail, "Personne ne vous a entendu ici.");
    lv_obj_t* row = ui::row(list, nullptr, title, detail, r.manual ? "manuel" : nullptr, on_result, (void*)&r);
    lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  }
}

// ---------------------------------------------------------------- repeaters view
void rep_detail(const wds::Repeater& r, char* out, size_t n) {
  char a[16], b[16];
  size_t l = r.heard ? snprintf(out, n, "%u ping%s", (unsigned)r.heard, r.heard > 1 ? "s" : "")
                     : snprintf(out, n, "Entendu pendant la session");   // a session saved before the counts existed
  if (r.has_snr) { fmt_snr(r.snr, a, sizeof a); l += snprintf(out + l, n - l, " · ici %s", a); }
  if (r.has_remote && l < n) { fmt_snr(r.remote_snr, b, sizeof b); l += snprintf(out + l, n - l, " · lui %s", b); }
  if (r.has_pos && r.far_m > 0 && l < n) { fmt_dist(r.far_m, a, sizeof a); snprintf(out + l, n - l, " · %s", a); }
}

void rep_refresh_row(lv_obj_t* row) {
  const wds::Repeater& r = wds::repeater((int)(intptr_t)lv_obj_get_user_data(row));
  char d[96], v[16] = "";
  rep_detail(r, d, sizeof d);
  ui::row_set_detail(row, d);
  if (r.last_ts) fmt_clock(r.last_ts, v, sizeof v);
  v[5] = 0;   // hh:mm
  ui::row_set_value(row, v);
  ui::signal_glyph_set(lv_obj_get_child(row, -1), r.has_snr ? ui::snr_bars(r.snr) : -1);
}

void on_repeater(lv_event_t* e) {
  const wds::Repeater& r = wds::repeater((int)(intptr_t)lv_event_get_user_data(e));
  if (!r.has_pos) { ui::toast("Position inconnue : ce relais ne l’a pas annoncée.", ui::Toast::Info); return; }
  char arg[48];
  snprintf(arg, sizeof arg, "at:%.6f,%.6f", r.lat_e6 / 1e6, r.lon_e6 / 1e6);
  g_rep_return = (int)(intptr_t)lv_event_get_user_data(e) + 1;
  ui::open("map", arg);
}

void build_repeaters() {
  int n = wds::repeater_count();
  char right[16];
  snprintf(right, sizeof right, "%d", n);
  ui::header(g_root, "Relais de la session", n ? right : nullptr);
  lv_obj_t* list = ui::column(g_root);
  g_rep_n = n;
  g_rep_pings = wds::stats().pings;
  if (!n) {
    ui::empty_state(list, ui::icon::TOWER, "Aucun relais pour l’instant",
                    wds::running() ? "Ceux qui entendent vos pings s’ajouteront ici." : "Démarrez une session pour voir qui vous entend.");
    return;
  }
  int* order = g_rep_order;
  int kept = g_rep_kept < n ? g_rep_kept : 0;   // indices are in the order first heard: the new ones are kept..n-1
  g_rep_kept = 0;
  for (int i = kept; i < n; i++) order[i] = i;
  for (int i = kept + 1; i < n; i++) {   // most heard first, then best signal; insertion sort, n <= 64
    int x = order[i], j = i;
    const wds::Repeater& a = wds::repeater(x);
    for (; j > kept; j--) {
      const wds::Repeater& b = wds::repeater(order[j - 1]);
      if (b.heard > a.heard || (b.heard == a.heard && (!a.has_snr || (b.has_snr && b.snr >= a.snr)))) break;
      order[j] = order[j - 1];
    }
    order[j] = x;
  }
  for (int k = 0; k < n; k++) {
    char name[40];
    repeater_name(wds::repeater(order[k]), name, sizeof name);
    lv_obj_t* row = ui::row(list, nullptr, name, " ", " ", on_repeater, (void*)(intptr_t)order[k]);
    lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    ui::signal_glyph(row, -1);
    g_rep_rows[k] = row;
    rep_refresh_row(row);
  }
  lv_obj_t* note = label(list, ui::font_small, ui::color::text_faint,
                         "ici : le relais reçu par le T-Deck · lui : le T-Deck reçu par le relais · distance : "
                         "le ping le plus lointain qu’il a entendu.");
  lv_obj_set_width(note, lv_pct(100));
  lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_pad_all(note, 8, 0);
}

// The focused row's repeater index, -1 when the focus is elsewhere.
int focused_repeater() {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  for (int k = 0; k < g_rep_n; k++) if (g_rep_rows[k] == f) return (int)(intptr_t)lv_obj_get_user_data(f);
  return -1;
}

void focus_repeater(int i) {
  for (int k = 0; k < g_rep_n; k++) if ((int)(intptr_t)lv_obj_get_user_data(g_rep_rows[k]) == i) lv_group_focus_obj(g_rep_rows[k]);
}

void refresh_repeaters() {
  if (wds::repeater_count() != g_rep_n) {   // a new one: add its row below, the focus stays on the same repeater
    int f = focused_repeater();
    g_rep_kept = g_rep_n;
    build();
    focus_repeater(f);
    return;
  }
  if (wds::stats().pings == g_rep_pings) return;
  g_rep_pings = wds::stats().pings;
  for (int k = 0; k < g_rep_n; k++) rep_refresh_row(g_rep_rows[k]);
}

// ---------------------------------------------------------------- summary and map QR
lv_obj_t* qr_box(lv_obj_t* parent, int size, const char* caption, int width) {
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, width, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(box, 4, 0);
  ui::qr(box, MAP_URL, size);
  lv_obj_t* l = label(box, ui::font_small, ui::color::text_dim, caption);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  return box;
}

lv_obj_t* fact(lv_obj_t* list, const char* key, const char* value) {
  lv_obj_t* v = ui::kv_row(list, key, value);
  lv_obj_set_style_min_height(lv_obj_get_parent(v), 22, 0);
  lv_obj_set_style_pad_hor(lv_obj_get_parent(v), 0, 0);   // one text line at PAD, inside the QR row too
  return v;
}

void build_summary() {
  ui::header(g_root, "Bilan de la session");
  lv_obj_t* page = ui::page(g_root);
  lv_obj_set_style_pad_top(page, ui::SP2, 0);
  lv_obj_set_style_pad_row(page, 0, 0);
  const wds::Stats& st = wds::stats();
  lv_obj_t* top = lv_obj_create(page);
  lv_obj_remove_style_all(top);
  lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(top, ui::SP4, 0);
  lv_obj_t* facts = lv_obj_create(top);
  lv_obj_remove_style_all(facts);
  lv_obj_set_height(facts, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(facts, 1);
  lv_obj_set_flex_flow(facts, LV_FLEX_FLOW_COLUMN);
  char b[96];
  uint32_t end = st.ended ? st.ended : mesh_api::now();
  fmt_duration(end > st.started ? end - st.started : 0, b, sizeof b);
  fact(facts, "Durée", b);
  fmt_dist(st.dist_m, b, sizeof b);
  fact(facts, "Distance", b);
  snprintf(b, sizeof b, "%u", (unsigned)st.pings);
  fact(facts, "Pings", b);
  if (st.pings) snprintf(b, sizeof b, "%u %%", (unsigned)((st.answered * 100 + st.pings / 2) / st.pings));
  fact(facts, "Entendus", st.pings ? b : "-");
  snprintf(b, sizeof b, "%u", (unsigned)st.repeaters);
  fact(facts, "Relais", b);
  qr_box(top, 100, "Carte sur le téléphone", 124);   // 29 modules of 3 px: 2 px ones do not scan from arm's length
  best_line(b, sizeof b);
  fact(page, "Meilleur", b[0] ? b : "aucun");
  upload_line(b, sizeof b);
  g_sum_upload = fact(page, "Envoi", b);
}

void build_qr() {
  ui::header(g_root, "Carte de couverture");
  lv_obj_t* page = ui::page(g_root);
  lv_obj_set_flex_align(page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_top(page, ui::SP2, 0);
  qr_box(page, 132, "Scannez pour voir la carte sur le téléphone : bemeshlink.app/#wardrive", 260);
}

// ---------------------------------------------------------------- settings view
const uint16_t DISTS[] = {100, 150, 250, 500};
const uint16_t EVERY[] = {0, 60, 120, 300};
const uint16_t PRIV[] = {0, 200, 500, 1000};

template <size_t N> uint16_t next_of(const uint16_t (&opts)[N], uint16_t cur) {
  for (size_t i = 0; i < N; i++) if (opts[i] == cur) return opts[(i + 1) % N];
  return opts[0];
}

lv_obj_t* value_of(lv_obj_t* row) { return lv_obj_get_child(row, -1); }

void refresh_settings() {
  wds::Config& c = wds::config();
  char b[96];
  fmt_dist(c.dist_m, b, sizeof b);
  set_text(value_of(g_set_dist), b);
  if (c.every_s) fmt_wait(c.every_s, b, sizeof b);
  set_text(value_of(g_set_every), c.every_s ? b : "Jamais");
  if (c.privacy_m) fmt_dist(c.privacy_m, b, sizeof b);
  set_text(value_of(g_set_priv), c.privacy_m ? b : "Désactivée");
  ui::row_set_detail(g_set_home, c.has_home ? "Domicile enregistré, sur l'appareil uniquement" : "Aucun domicile enregistré");
  upload_line(b, sizeof b);
  ui::row_set_detail(g_set_send, b);
}

lv_obj_t* setting(lv_obj_t* list, const char* title, const char* detail, lv_event_cb_t cb) {
  lv_obj_t* r = ui::row(list, nullptr, title, detail, " ", cb, nullptr);
  lv_obj_add_flag(r, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_set_style_text_color(value_of(r), ui::color::accent, 0);
  lv_obj_set_style_text_font(value_of(r), ui::font_body, 0);
  return r;
}

void build_settings(bool from_qr) {
  ui::header(g_root, "Réglages du wardrive");
  lv_obj_t* list = ui::column(g_root);
  wds::Config& c = wds::config();

  ui::section(list, "PINGS AUTOMATIQUES");
  g_set_dist = setting(list, "Distance entre deux pings", nullptr, [](lv_event_t*) {
    wds::config().dist_m = next_of(DISTS, wds::config().dist_m);
    wds::save_config();
    refresh_settings();
  });
  g_set_every = setting(list, "Délai maximum", "Ping même avant la distance, si vous avancez", [](lv_event_t*) {
    wds::config().every_s = next_of(EVERY, wds::config().every_s);
    wds::save_config();
    refresh_settings();
  });
  lv_obj_t* t1 = ui::toggle(list, "Découverte des relais après chaque ping", c.disc, [](lv_event_t* e) {
    wds::config().disc = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
    wds::save_config();
  }, nullptr);
  lv_obj_t* t3 = ui::toggle(list, "Éviter les zones déjà mesurées", c.skip_covered, [](lv_event_t* e) {
    wds::config().skip_covered = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
    wds::save_config();
  }, nullptr);
  lv_obj_t* t4 = ui::toggle(list, "Son à chaque ping", c.sound, [](lv_event_t* e) {
    wds::config().sound = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
    wds::save_config();
  }, nullptr);

  ui::section(list, "ENVOI VERS BEMESHLINK.APP");
  lv_obj_t* t2 = ui::toggle(list, "Envoi automatique en Wi-Fi", c.auto_upload, [](lv_event_t* e) {
    wds::config().auto_upload = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
    wds::save_config();
  }, nullptr);
  g_set_send = ui::row(list, nullptr, "Envoyer maintenant", "-", nullptr, [](lv_event_t*) {
    wds::Queue q = wds::queue();
    if (!q.items) ui::toast("Rien à envoyer.", ui::Toast::Info);
    else if (!q.online) ui::toast("Pas de Wi-Fi : les mesures attendent sur l'appareil.", ui::Toast::Warn);
    else if (wds::upload_now()) ui::toast("Envoi en cours.", ui::Toast::Info);
    refresh_settings();
  }, nullptr);
  lv_obj_t* qr = ui::row_nav(list, nullptr, "Voir la carte sur le téléphone", "bemeshlink.app/#wardrive", nullptr,
                             [](lv_event_t*) { open_view(View::Qr); }, nullptr);
  lv_obj_t* back_to = from_qr ? qr : nullptr;   // back from the QR: where the user was

  ui::section(list, "VIE PRIVÉE");
  g_set_priv = setting(list, "Zone privée", "Aucun ping autour du domicile", [](lv_event_t*) {
    wds::Config& c = wds::config();
    c.privacy_m = next_of(PRIV, c.privacy_m);
    wds::save_config();
    if (c.privacy_m && !c.has_home) ui::toast("Définissez d'abord le domicile, sur place.", ui::Toast::Info);
    refresh_settings();
  });
  g_set_home = ui::row(list, nullptr, "Définir le domicile ici", "-", nullptr, [](lv_event_t*) {
    if (wds::set_home_here()) ui::toast("Domicile enregistré ici.", ui::Toast::Ok);
    else ui::toast("Pas de position GPS pour l'instant.", ui::Toast::Warn);
    refresh_settings();
  }, nullptr);
  lv_obj_t* note = label(list, ui::font_small, ui::color::text_faint,
                         "Le ping ne transmet pas votre position sur les ondes. bemeshlink.app ne publie que des "
                         "carrés de quelques centaines de mètres.");
  lv_obj_set_width(note, lv_pct(100));
  lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_pad_all(note, 4, 0);
  // the kit's rows do not scroll themselves into view on trackball focus
  for (lv_obj_t* o : {lv_obj_get_parent(t1), lv_obj_get_parent(t2), lv_obj_get_parent(t3), lv_obj_get_parent(t4), g_set_send, qr,
                      g_set_home})
    lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  if (back_to) lv_group_focus_obj(back_to);
  refresh_settings();
}

// ---------------------------------------------------------------- lifecycle
void forget_widgets() {
  g_queue_lbl = g_dot = g_title = g_detail = g_card_cap = g_card_body = g_card_glyph = g_actions = g_sum_upload = nullptr;
  g_set_dist = g_set_every = g_set_priv = g_set_home = g_set_send = nullptr;
  for (auto& s : g_stat) s = nullptr;
  g_rep_n = 0;
}

void build() {
  static View built = View::Live;
  bool from_qr = built == View::Qr;
  built = g_view;
  if (!g_root) return;
  lv_group_remove_all_objs(ui::group());   // before the clean, or the group refocuses dying objects
  lv_obj_clean(g_root);
  forget_widgets();
  switch (g_view) {
    case View::Live: build_live(); break;
    case View::Results: build_results(); break;
    case View::Settings: build_settings(from_qr); break;
    case View::Repeaters: build_repeaters(); break;
    case View::Summary: build_summary(); break;
    case View::Qr: build_qr(); break;
  }
  g_seen = wds::changes();
}

void tick(lv_timer_t*) {
  uint32_t now = lv_tick_get();
  bool second = now - g_last_tick >= 1000;
  if (wds::changes() == g_seen && !second) return;
  g_seen = wds::changes();
  if (second) g_last_tick = now;
  char b[96];
  switch (g_view) {
    case View::Live: refresh_live(); break;
    case View::Settings: refresh_settings(); break;
    case View::Results: if (newest() != g_results_newest) build(); break;   // a ping finished: rows point into the ring
    case View::Repeaters: refresh_repeaters(); break;
    case View::Summary: upload_line(b, sizeof b); set_text(g_sum_upload, b); break;
    case View::Qr: break;
  }
}

void create(lv_obj_t* root) {
  g_root = root;
  // back from a repeater's map: its row again
  // shortcut: Home from the map also lands there next time, upgrade if nav tells back from home
  g_view = g_rep_return ? View::Repeaters : View::Live;
  build();
  focus_repeater(g_rep_return - 1);
  g_rep_return = 0;
  g_timer = lv_timer_create(tick, 200, nullptr);
}

void destroy() {
  if (g_timer) lv_timer_delete(g_timer);
  g_timer = nullptr;
  g_root = nullptr;
  forget_widgets();
}

bool on_back() {
  if (g_view == View::Live) return false;
  open_view(g_view == View::Qr ? View::Settings : View::Live);
  return true;
}

void bg_loop() {
  wds::loop();
  static char last[24] = "x";
  char a[20] = "";
  if (wds::running()) {
    bool fix = wds::phase() != wds::Phase::WaitFix;
    snprintf(a, sizeof a, fix ? "WD %u" : "WD sans GPS", (unsigned)wds::stats().pings);
  }
  if (strcmp(a, last)) {
    snprintf(last, sizeof last, "%s", a);
    ui::set_activity("wardrive", a[0] ? a : nullptr);
  }
}
}  // namespace

App app_wardrive = {"wardrive", "Wardrive", LV_SYMBOL_GPS, 0, create, destroy, on_back, wds::boot, bg_loop, false};
