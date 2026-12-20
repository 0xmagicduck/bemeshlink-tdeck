// Wardrive: maps who hears this T-Deck while driving or walking, for bemeshlink.app's coverage model.
// Three views in one screen: live (default), results (per ping) and settings. The session itself lives in
// wd_session.cpp and keeps running from bg_loop when the user leaves.
#include "ui/ui.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "wd_session.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace {

enum class View { Live, Results, Settings };
View g_view = View::Live;
lv_obj_t* g_root;
lv_timer_t* g_timer;
uint32_t g_seen = ~0u, g_last_tick, g_results_newest;
uint32_t newest();

// live view widgets
lv_obj_t *g_queue_lbl, *g_dot, *g_title, *g_detail;
lv_obj_t *g_stat[4];
lv_obj_t *g_card_cap, *g_card_body;
lv_obj_t *g_actions;
bool g_actions_running;
// settings view rows whose value changes
lv_obj_t *g_set_dist, *g_set_every, *g_set_priv, *g_set_home, *g_set_send;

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
  else { snprintf(out, n, m < 10000 ? "%.1f km" : "%.0f km", m / 1000); comma(out); }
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

// A repeater's name from the contacts (by key prefix), else its hex id in capitals.
void repeater_name(const wd::Heard& h, char* out, size_t n) {
  mesh_api::Contact c;
  bool found = false;
  if (h.disc) {
    found = mesh_api::contact_find(h.key, 32, c);
  } else {
    uint8_t prefix[4];
    int len = (int)strlen(h.id) / 2;
    for (int i = 0; i < len && i < 4; i++) {
      unsigned v;
      sscanf(h.id + 2 * i, "%2x", &v);
      prefix[i] = (uint8_t)v;
    }
    found = len > 0 && mesh_api::contact_find(prefix, len < 4 ? len : 4, c);
  }
  if (found) snprintf(out, n, "%s", c.name);
  else {
    snprintf(out, n, "Relais %s", h.id);
    for (char* p = out + 7; *p; p++) if (*p >= 'a' && *p <= 'f') *p -= 32;
  }
}

// "Atomium +7,2 dB · Flagey -3,5 dB · Relais C7", one entry per repeater, best SNR first.
void heard_line(const wds::Result& r, char* out, size_t n) {
  out[0] = 0;
  bool used[wd::MAX_HEARD] = {};
  for (int k = 0; k < r.n; k++) {
    int best = -1;
    for (int i = 0; i < r.n; i++) {
      if (used[i]) continue;
      bool dup = false;   // an echo and a discovery answer from the same repeater: show once
      for (int j = 0; j < r.n && !dup; j++) dup = used[j] && !strcmp(r.heard[i].id, r.heard[j].id);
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
  if (q.busy) snprintf(b, sizeof b, "Envoi...");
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
      dot = ui::color::accent;
      if (v.d == wd::Decision::Cooldown) {
        fmt_wait(v.wait_s, b, sizeof b);
        snprintf(t, sizeof t, "Prochain ping dans %s", b);
        snprintf(d, sizeof d, "Une pause pour ménager le réseau.");
      } else if (v.d == wd::Decision::Move) {
        fmt_dist((float)v.left_m, b, sizeof b);
        snprintf(t, sizeof t, "Prochain ping dans %s", b);
        if (v.wait_s) { char w[24]; fmt_wait(v.wait_s, w, sizeof w); snprintf(d, sizeof d, "Ou dans %s si vous avancez.", w); }
        else snprintf(d, sizeof d, "Avancez, il partira tout seul.");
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

  // the ping being heard, else the last one
  bool live = ph == wds::Phase::Pinging || ph == wds::Phase::Discovering;
  const wds::Result* r = live ? &wds::live() : wds::history_count() ? &wds::history(0) : nullptr;
  char body[200];
  if (!r) {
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
  lv_obj_set_style_pad_column(stats, 10, 0);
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
  lv_obj_add_event_cb(card, [](lv_event_t*) { open_view(View::Results); }, LV_EVENT_CLICKED, nullptr);
  lv_group_add_obj(ui::group(), card);
  g_card_cap = label(card, ui::font_small, ui::color::text_faint, "");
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
  icon_button(g_actions, LV_SYMBOL_SETTINGS, [](lv_event_t*) { open_view(View::Settings); });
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
  set_text(lv_obj_get_child(lv_obj_get_child(g_set_home, 0), 1),
           c.has_home ? "Domicile enregistré, sur l'appareil uniquement" : "Aucun domicile enregistré");
  wds::Queue q = wds::queue();
  lv_obj_t* detail = lv_obj_get_child(lv_obj_get_child(g_set_send, 0), 1);
  if (q.busy) snprintf(b, sizeof b, "Envoi en cours...");
  else if (!q.items) snprintf(b, sizeof b, q.uploaded ? "Tout est envoyé (%u)" : "Rien en attente", (unsigned)q.uploaded);
  else if (!q.online) snprintf(b, sizeof b, "%u en attente · pas de Wi-Fi", (unsigned)q.items);
  else if (q.retry_in_s) snprintf(b, sizeof b, "%u en attente · nouvel essai dans %u s", (unsigned)q.items, (unsigned)q.retry_in_s);
  else snprintf(b, sizeof b, "%u en attente", (unsigned)q.items);
  set_text(detail, b);
}

lv_obj_t* setting(lv_obj_t* list, const char* title, const char* detail, lv_event_cb_t cb) {
  lv_obj_t* r = ui::row(list, nullptr, title, detail, " ", cb, nullptr);
  lv_obj_add_flag(r, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_set_style_text_color(value_of(r), ui::color::accent, 0);
  lv_obj_set_style_text_font(value_of(r), ui::font_body, 0);
  return r;
}

void build_settings() {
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
  for (lv_obj_t* o : {lv_obj_get_parent(t1), lv_obj_get_parent(t2), g_set_send, g_set_home}) lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  refresh_settings();
}

// ---------------------------------------------------------------- lifecycle
void build() {
  if (!g_root) return;
  lv_obj_clean(g_root);
  g_queue_lbl = g_dot = g_title = g_detail = g_card_cap = g_card_body = g_actions = nullptr;
  g_set_dist = g_set_every = g_set_priv = g_set_home = g_set_send = nullptr;
  for (auto& s : g_stat) s = nullptr;
  if (g_view == View::Live) build_live();
  else if (g_view == View::Results) build_results();
  else build_settings();
  g_seen = wds::changes();
}

void tick(lv_timer_t*) {
  uint32_t now = lv_tick_get();
  bool second = now - g_last_tick >= 1000;
  if (wds::changes() == g_seen && !second) return;
  g_seen = wds::changes();
  if (second) g_last_tick = now;
  if (g_view == View::Live) refresh_live();
  else if (g_view == View::Settings) refresh_settings();
  else if (newest() != g_results_newest) build();   // a ping finished: rows point into the ring, rebuild
}

void create(lv_obj_t* root) {
  g_root = root;
  g_view = View::Live;
  build();
  g_timer = lv_timer_create(tick, 200, nullptr);
}

void destroy() {
  if (g_timer) lv_timer_delete(g_timer);
  g_timer = nullptr;
  g_root = nullptr;
  g_queue_lbl = g_dot = g_title = g_detail = g_card_cap = g_card_body = g_actions = nullptr;
  g_set_dist = g_set_every = g_set_priv = g_set_home = g_set_send = nullptr;
  for (auto& s : g_stat) s = nullptr;
}

bool on_back() {
  if (g_view == View::Live) return false;
  open_view(View::Live);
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
