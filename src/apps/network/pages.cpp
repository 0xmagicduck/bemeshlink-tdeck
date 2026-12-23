// The Réseau views behind a key or an area: repeater card (/nodes/{pk} + /history/{pk}), watched
// repeaters with down/up alerts, my province's outages and bottlenecks, the #BEmesh settings check,
// free prefix suggestion, QR codes and sharing to a channel. Data lives in RAM and is fetched on demand;
// only the watched list is kept on SPIFFS.
#include "internal.h"
#include "shared.h"
#include "core/mesh_api.h"
#include "core/sound.h"
#include "core/sys.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace netdata;

namespace netapp {

// ---------------------------------------------------------------- requests
// One answer per screen: LOADING, then OK or the HTTP status of the failure. gen drops late answers of
// a repeater or area the user has already left.
constexpr int LOADING = 0, OK = 200;
static constexpr int UNASKED = -100;   // no area or no position yet: ask when it comes
static int g_card_st, g_prov_st, g_prefix_st = UNASKED, g_bemesh_st;
static bool g_necks_blind;             // the bottlenecks came before the directory: they were all dropped
static uint32_t g_card_gen;
static Card* g_card;
static Province* g_prov;
static Prefixes* g_prefix;
static Bemesh g_bemesh;
static char g_qr[200], g_qr_title[32];

static int fail_of(const net::Response& r) { return r.status == 200 ? -10 : r.status ? r.status : -1; }

static void get(const char* path, net::Callback cb, uint32_t ctx) {
  char u[200];
  url(u, sizeof u, path);
  net::request("GET", u, "", nullptr, cb, (void*)(uintptr_t)ctx);
}

static void refresh(View v) {
  if (shown() && view() == v) render();
}

// ---------------------------------------------------------------- watched repeaters
static Watch g_watch;
static const char* const WATCH_FILE = "/net_watch.bin";
static uint32_t g_polled_ms;
static int g_polling = -1;   // index of the request in flight, -1 = none

int watched_down() {
  int n = 0;
  for (int i = 0; i < g_watch.n; i++) n += is_down(g_watch.w[i].confirmed);
  return n;
}

static void watch_save() { save_blob(WATCH_FILE, &g_watch, sizeof g_watch); }

static void watch_apply(Watched& w, uint8_t status) {
  uint8_t before = w.confirmed;
  int change = watch_update(w, status);
  if (clock_ok()) w.checked = mesh_api::now();
  if (w.confirmed != before) watch_save();
  if (!change) return;
  char t[96];
  snprintf(t, sizeof t, change < 0 ? "%s est en panne" : "%s est de retour", w.name);
  ui::toast(t, change < 0 ? ui::Toast::Error : ui::Toast::Ok);
  sound::notify(change < 0 ? sound::Kind::Direct : sound::Kind::Channel);   // silent at night
  update_badge();
}

static void poll_next(int i);
static void on_poll(const net::Response& r, void* ctx) {
  int i = (int)(uintptr_t)ctx;
  Card c = {};
  bool ok = r.status == 200 && parse_node(r.body.data(), r.body.size(), c);
  // by key, not by index: the list may have changed while the request was away
  int k = ok ? watch_find(g_watch, c.pk) : -1;
  if (k >= 0) watch_apply(g_watch.w[k], c.status);
  if (r.status <= 0) { g_polling = -1; return; }   // offline: the next round will do
  poll_next(i + 1);
}
static void poll_next(int i) {
  if (i >= g_watch.n) { g_polling = -1; refresh(V_WATCH); refresh(V_OVERVIEW); return; }
  g_polling = i;
  char path[96];
  snprintf(path, sizeof path, "nodes/%s", g_watch.w[i].pk);
  get(path, on_poll, i);
}

static void poll_watch(uint32_t min_gap_ms) {
  if (g_polling >= 0 || !g_watch.n || net::state() != net::State::Online) return;
  if (g_polled_ms && sys::millis() - g_polled_ms < min_gap_ms) return;
  g_polled_ms = sys::millis() | 1;
  poll_next(0);
}

void pages_loop() { poll_watch(15 * 60000); }

void pages_boot() {
  if (load_blob(WATCH_FILE, &g_watch, sizeof g_watch) && g_watch.n > WATCH_MAX) g_watch.n = 0;
}

void watch_summary(char* out, size_t n) {
  int down = watched_down();
  if (!g_watch.n) snprintf(out, n, "Soyez prévenu d’une panne");
  else if (down) snprintf(out, n, "%d en panne sur %d suivi%s", down, g_watch.n, g_watch.n > 1 ? "s" : "");
  else snprintf(out, n, "%d suivi%s · pas de panne", g_watch.n, g_watch.n > 1 ? "s" : "");
}

// ---------------------------------------------------------------- repeater card
static void on_history(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_card_gen) return;
  if (r.status == 200) parse_history(r.body.data(), r.body.size(), *g_card);
  refresh(V_CARD);
}
static void on_node(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_card_gen) return;
  bool ok = r.status == 200 && parse_node(r.body.data(), r.body.size(), *g_card);
  g_card_st = ok ? OK : fail_of(r);
  if (ok) {
    int k = watch_find(g_watch, g_card->pk);
    if (k >= 0) watch_apply(g_watch.w[k], g_card->status);
    char path[96];
    snprintf(path, sizeof path, "history/%s", g_card->pk);
    get(path, on_history, g_card_gen);
    load_directory();   // neighbour names
  }
  refresh(V_CARD);
}

static void fetch_card() {
  g_card_st = LOADING;
  char path[96];
  snprintf(path, sizeof path, "nodes/%s", g_card->pk);
  get(path, on_node, ++g_card_gen);
}

void open_card(const char* pk, const char* name) {
  if (!g_card) g_card = (Card*)malloc(sizeof(Card));
  if (!g_card) return;
  // pk and name may point into the card being replaced (a neighbour row)
  char k[65], n[33];
  snprintf(k, sizeof k, "%s", pk);
  snprintf(n, sizeof n, "%s", name);
  memset(g_card, 0, sizeof *g_card);
  memcpy(g_card->pk, k, sizeof k);
  memcpy(g_card->name, n, sizeof n);
  clean_name(g_card->name);
  if (net::state() == net::State::Online) fetch_card();
  else g_card_st = -1;
  open_view(V_CARD);
}

// Failure or loading state of an on-demand view. True when it drew one.
static bool waiting(lv_obj_t* col, int st, lv_event_cb_t retry, const char* unknown = nullptr) {
  if (st == OK) return false;
  if (st == LOADING) { ui::loading(col, "bemeshlink.app répond…"); return true; }
  bool online = net::state() == net::State::Online;
  lv_obj_t* box = st == 404 && unknown
      ? ui::empty_state(col, LV_SYMBOL_EYE_CLOSE, unknown, "bemeshlink.app ne le connaît pas, ou plus depuis 7 jours.")
      : ui::empty_state(col, online ? LV_SYMBOL_WARNING : LV_SYMBOL_WIFI, online ? "Serveur injoignable" : "Hors ligne",
                        online ? "bemeshlink.app ne répond pas pour le moment." : "Connectez le Wi-Fi puis réessayez.");
  lv_obj_set_style_pad_row(box, 6, 0);
  ui::focus(ui::button(box, "Réessayer", true, retry, nullptr));
  return true;
}

static void card_retry(lv_event_t*) { if (net::state() == net::State::Online) fetch_card(); render(-1); }

static lv_color_t hour_color(char h) {
  return h == 'U' ? ui::color::ok : h == 'Q' ? ui::color::warn : (h == 'L' || h == 'D') ? ui::color::danger : ui::color::surface2;
}

// The last 7 days, one column per hour; runs of the same state are drawn as one rectangle.
static void strip_draw(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  int w = lv_area_get_width(&a), n = (int)strlen(g_card->hours);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  for (int i = 0, j; i < n; i = j) {
    for (j = i + 1; j < n && g_card->hours[j] == g_card->hours[i];) j++;
    lv_area_t r = {a.x1 + i * w / n, a.y1, a.x1 + j * w / n - 1, a.y2};
    d.bg_color = hour_color(g_card->hours[i]);
    lv_draw_rect(layer, &d, &r);
  }
}

static void watch_cb(lv_event_t*) {
  int k = watch_find(g_watch, g_card->pk);
  if (k >= 0) {
    memmove(&g_watch.w[k], &g_watch.w[k + 1], (g_watch.n - k - 1) * sizeof(Watched));
    g_watch.n--;
  } else if (g_watch.n == WATCH_MAX) {
    ui::toast("8 répéteurs suivis au maximum", ui::Toast::Warn);
    return;
  } else {
    Watched& w = g_watch.w[g_watch.n++];
    memset(&w, 0, sizeof w);
    memcpy(w.pk, g_card->pk, sizeof w.pk);
    memcpy(w.name, g_card->name, sizeof w.name);
    w.status = g_card->status;
    w.confirmed = is_down(w.status) || w.status == ST_UP ? w.status : ST_UNKNOWN;   // no alert for what is on screen
    if (clock_ok()) w.checked = mesh_api::now();
    ui::toast("Alerte en cas de panne ou de retour (vérifié toutes les 15 min)", ui::Toast::Ok);
  }
  watch_save();
  update_badge();
  render();
}

static void relay_url(char* out, size_t n) { snprintf(out, n, "%s/relais/%.16s", net::api_base(), g_card->pk); }

static void card_qr(lv_event_t*) {
  char u[128];
  relay_url(u, sizeof u);
  open_qr(g_card->name, u);
}

static void card_share(lv_event_t*) {
  char name[33], msg[200], u[128];
  snprintf(name, sizeof name, "%s", g_card->name);
  cut_utf8(name, 24);
  relay_url(u, sizeof u);
  const char* st = g_card->status == ST_UP ? "en service" : g_card->status == ST_UNCERTAIN ? "incertain"
                 : is_down(g_card->status) ? "en panne" : "silencieux";
  snprintf(msg, sizeof msg, "%s : %s %s", name, st, u);
  share(msg);
}

static void card_map(lv_event_t*) {
  char arg[48] = "";
  if (!isnan(g_card->lat) && !isnan(g_card->lon)) snprintf(arg, sizeof arg, "at:%.5f,%.5f", g_card->lat, g_card->lon);
  leave_to("map", arg);
}

static void card_merle(lv_event_t*) {
  char arg[80];
  snprintf(arg, sizeof arg, "relay:%s", g_card->pk);
  leave_to("merle", arg);
}

static void on_bemesh(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_card_gen) return;
  bool ok = r.status == 200 && parse_bemesh(r.body.data(), r.body.size(), g_card->pk, g_bemesh);
  g_bemesh_st = ok ? OK : fail_of(r);
  refresh(V_BEMESH);
}
static void fetch_bemesh() {
  g_bemesh_st = net::state() == net::State::Online ? LOADING : -1;
  if (g_bemesh_st == LOADING) get("bemesh", on_bemesh, g_card_gen);
}
static void card_bemesh(lv_event_t*) { fetch_bemesh(); open_view(V_BEMESH); }
static void bemesh_retry(lv_event_t*) { fetch_bemesh(); render(-1); }

// Name of a repeater known by the first 4 bytes of its key.
static const char* name_of(uint32_t id, char* buf, size_t n) {
  if (const DirEntry* e = dir_find(directory(), id)) return e->name;
  snprintf(buf, n, "Répéteur %08x", (unsigned)id);
  return buf;
}

static void build_card(lv_obj_t* col) {
  const Card& c = *g_card;
  if (waiting(col, g_card_st, card_retry, "Répéteur inconnu")) return;
  char s[128], v[24], w[24];

  lv_obj_t* hero = reading_card(col);
  lv_obj_set_style_pad_all(hero, 10, 0);
  lv_obj_set_style_pad_row(hero, 4, 0);
  wrap(hero, c.name[0] ? c.name : "Sans nom", ui::font_title, ui::color::text);
  lv_obj_t* line = plain(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(line, 8, 0);
  pill(line, status_fr(c.status), status_color(c.status));
  if (c.area[0]) text(line, area_name(c.area), ui::font_small, ui::color::text_dim);
  if (!isnan(c.relays_24h)) {
    fmt_int(v, sizeof v, lroundf(c.relays_24h));
    snprintf(s, sizeof s, "%s paquets relayés en 24 h", v);
    wrap(hero, s, ui::font_small, ui::color::text_dim);
  }

  if (c.hours[0]) {
    lv_obj_t* box = ui::card(col);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(box, 8, 0);
    lv_obj_set_style_pad_row(box, 4, 0);
    if (!isnan(c.up7)) {
      snprintf(s, sizeof s, "7 derniers jours · disponible %d %%", (int)lroundf(c.up7 * 100));
    } else {
      snprintf(s, sizeof s, "7 derniers jours");
    }
    text(box, s, ui::font_small, ui::color::text_dim);
    lv_obj_t* strip = plain(box, LV_FLEX_FLOW_ROW);
    lv_obj_set_height(strip, 14);
    lv_obj_add_event_cb(strip, strip_draw, LV_EVENT_DRAW_MAIN, nullptr);
    wrap(box, "Vert : en service · orange : incertain · rouge : panne", ui::font_small, ui::color::text_faint);
  }

  bool watched = watch_find(g_watch, c.pk) >= 0;
  oneline(ui::row(col, watched ? LV_SYMBOL_CLOSE : LV_SYMBOL_BELL, watched ? "Ne plus surveiller" : "Surveiller ce répéteur",
                  watched ? "Vous êtes prévenu des pannes" : "Alerte s’il tombe ou revient", nullptr, watch_cb, nullptr));
  oneline(ui::row(col, ui::icon::SLIDERS, "Réglages #BEmesh", "Ce que ses paquets montrent", nullptr, card_bemesh, nullptr));
  oneline(ui::row(col, ui::icon::QUESTION, "Demander à Merle", "Une question sur ce répéteur", nullptr, card_merle, nullptr));
  oneline(ui::row(col, ui::icon::QR, "Sa page web", "QR code vers bemeshlink.app", nullptr, card_qr, nullptr));
  oneline(ui::row(col, ui::icon::LINK, "Partager son état", "Message dans un canal", nullptr, card_share, nullptr));
  if (!isnan(c.lat)) oneline(ui::row(col, ui::icon::LOCATION, "Carte", "Où il se trouve", nullptr, card_map, nullptr));

  ui::section(col, "DÉTAILS");
  lv_obj_t* facts = reading_card(col);
  auto fact = [&](const char* k, const char* val) { ui::kv_row(facts, k, val); };
  if (!isnan(c.last_advert_h)) { fmt_ago(v, sizeof v, lroundf(c.last_advert_h * 3600)); fact("Dernière annonce", v); }
  if (!isnan(c.up30)) { snprintf(v, sizeof v, "%d %%", (int)lroundf(c.up30 * 100)); fact("Disponible sur 30 j", v); }
  if (!isnan(c.range50_km)) { fmt_km(v, sizeof v, c.range50_km); fact("Portée typique", v); }
  if (!isnan(c.duty_24h)) { fmt_dec(w, sizeof w, c.duty_24h * 100, 1); snprintf(v, sizeof v, "%s %%", w); fact("Temps d’émission", v); }
  fact("Horloge", clock_fr(c.clock));
  if (c.clock[0] && strcmp(c.clock, "ok") && strcmp(c.clock, "unset") && fabsf(c.clock_offset_s) >= 60) {
    float off = fabsf(c.clock_offset_s);
    if (off < 5400) snprintf(v, sizeof v, "%d min", (int)(off / 60));
    else if (off < 172800) snprintf(v, sizeof v, "%d h", (int)(off / 3600));
    else snprintf(v, sizeof v, "%d jours", (int)(off / 86400));
    fact("Décalage", v);
  }

  if (c.nneigh) {
    ui::section(col, "VOISINS");
    for (int i = 0; i < c.nneigh; i++) {
      const Neighbour& x = c.neigh[i];
      char buf[24], km[16] = "", snr[24] = "";
      const char* nm = name_of(x.id, buf, sizeof buf);
      if (!isnan(x.km)) fmt_km(km, sizeof km, x.km);
      if (!isnan(x.snr_in)) { fmt_dec(v, sizeof v, x.snr_in, 1); snprintf(snr, sizeof snr, "SNR %s dB", v); }
      row_icon_color(oneline(ui::row(col, ui::icon::SIGNAL, nm, snr[0] ? snr : nullptr, km, nullptr, nullptr)), ui::color::text_dim);
    }
  }
}

// ---------------------------------------------------------------- #BEmesh
static void build_bemesh(lv_obj_t* col) {
  if (waiting(col, g_bemesh_st, bemesh_retry)) return;
  if (!g_bemesh.found) {
    ui::empty_state(col, LV_SYMBOL_EYE_CLOSE, "Pas de vérification", "Ce répéteur n’a pas encore assez de paquets analysés.");
    return;
  }
  int warn = 0;
  for (int i = 0; i < BEMESH_RULES; i++) warn += g_bemesh.state[i] == CHECK_WARN;
  lv_obj_t* head = reading_card(col);
  wrap(head, g_card->name[0] ? g_card->name : "Sans nom", ui::font_body_strong, ui::color::text);
  char s[160];
  if (warn) snprintf(s, sizeof s, "%d réglage%s à vérifier. Les commandes se tapent dans la console du répéteur.", warn, warn > 1 ? "s" : "");
  else snprintf(s, sizeof s, "Rien à corriger dans ce que ses paquets montrent.");
  wrap(head, s, ui::font_small, ui::color::text_dim);
  for (int pass = CHECK_WARN; pass >= CHECK_UNKNOWN; pass--) {
    for (int i = 0; i < BEMESH_RULES; i++) {
      if (g_bemesh.state[i] != pass) continue;
      lv_obj_t* card = reading_card(col);
      lv_obj_t* line = plain(card, LV_FLEX_FLOW_ROW);
      lv_obj_set_style_pad_column(line, 8, 0);
      lv_obj_t* l = wrap(line, bemesh_label(i), ui::font_body, ui::color::text);
      lv_obj_set_width(l, 0);
      lv_obj_set_flex_grow(l, 1);
      pill(line, pass == CHECK_WARN ? "à corriger" : pass == CHECK_OK ? "conforme" : "non mesuré",
           pass == CHECK_WARN ? ui::color::warn : pass == CHECK_OK ? ui::color::ok : ui::color::text_faint);
      if (pass == CHECK_WARN) {
        const char* fix = bemesh_fix(i);
        wrap(card, fix ? fix : i == 3 ? "Ajoutez la portée be puis celle de la province." : i == 5 ? "Son annonce ne contient pas de position."
                 : i == 6 ? "Un voisin partage le début de sa clé." : "Réglez son horloge.",
             fix ? ui::font_mono : ui::font_small, ui::color::text_dim);
      }
    }
  }
}

// ---------------------------------------------------------------- watched list
static void watched_cb(lv_event_t* e) {
  int i = (int)(uintptr_t)lv_event_get_user_data(e);
  if (i < g_watch.n) open_card(g_watch.w[i].pk, g_watch.w[i].name);
}
static void contact_cb(lv_event_t* e) {
  mesh_api::Contact c;
  if (!mesh_api::contact_at((int)(uintptr_t)lv_event_get_user_data(e), c)) return;
  char pk[65];
  for (int i = 0; i < 32; i++) snprintf(pk + 2 * i, 3, "%02x", c.pub_key[i]);
  open_card(pk, c.name);
}

static void build_watch(lv_obj_t* col) {
  if (g_watch.n) {
    for (int i = 0; i < g_watch.n; i++) {
      const Watched& w = g_watch.w[i];
      char s[64], ago[32] = "";
      if (w.checked && clock_ok() && mesh_api::now() >= w.checked) fmt_ago(ago, sizeof ago, mesh_api::now() - w.checked);
      snprintf(s, sizeof s, "%s%s%s", status_fr(w.status), ago[0] ? " · vu " : "", ago);
      row_dot(oneline(ui::row_nav(col, LV_SYMBOL_BULLET, w.name[0] ? w.name : "Sans nom", s, nullptr, watched_cb, (void*)(uintptr_t)i)),
              status_color(w.status));
    }
    lv_obj_t* hint = wrap(col, "Vérifiés toutes les 15 min avec le Wi-Fi, sauf en mode économie.", ui::font_small, ui::color::text_faint);
    lv_obj_set_style_pad_hor(hint, 4, 0);
  }
  int listed = 0;
  mesh_api::Contact c;
  for (int i = 0; i < mesh_api::contact_count() && listed < 30; i++) {
    if (!mesh_api::contact_at(i, c) || c.type != mesh_api::TYPE_REPEATER) continue;
    if (!listed++) ui::section(col, "MES CONTACTS");
    char name[33];
    snprintf(name, sizeof name, "%.32s", c.name);
    clean_name(name);
    oneline(ui::row_nav(col, ui::icon::SIGNAL, name, "Voir sa fiche", nullptr, contact_cb, (void*)(uintptr_t)i));
  }
  if (!listed && !g_watch.n)
    ui::empty_state(col, LV_SYMBOL_BELL, "Aucun répéteur suivi", "Ouvrez la fiche d’un répéteur proche, puis « Surveiller ».");
}

// ---------------------------------------------------------------- province
static void on_necks(const net::Response& r, void*) {
  g_necks_blind = !directory().n;
  if (r.status == 200) parse_bottlenecks(r.body.data(), r.body.size(), directory(), *g_prov);
  g_prov_st = OK;   // the outages are there; bottlenecks are extra
  refresh(V_PROV);
}
static void on_incidents(const net::Response& r, void*) {
  if (r.status != 200 || !parse_incidents(r.body.data(), r.body.size(), *g_prov)) {
    g_prov_st = fail_of(r);
    refresh(V_PROV);
    return;
  }
  get("bottlenecks", on_necks, 0);
}
static void fetch_prov() {
  const char* area = network_data::home_area();
  if (!g_prov) g_prov = (Province*)calloc(1, sizeof(Province));
  if (!g_prov || !area[0]) return;
  if (g_prov_st == LOADING && !strcmp(g_prov->area, area) && net::busy()) return;
  memset(g_prov, 0, sizeof *g_prov);
  snprintf(g_prov->area, sizeof g_prov->area, "%s", area);
  g_prov->load = NAN;
  if (net::state() != net::State::Online) { g_prov_st = -1; return; }
  g_prov_st = LOADING;
  load_directory();   // bottlenecks carry keys only: the directory gives their province
  char path[64];
  snprintf(path, sizeof path, "incidents?open=true&area=%s&limit=%d", area, INC_MAX);
  get(path, on_incidents, 0);
}
void open_prov() {
  fetch_prov();
  open_view(V_PROV);
}
static void prov_retry(lv_event_t*) { fetch_prov(); render(-1); }

static void open_by_id(uint32_t id) {
  // the card needs the whole key: the outages have it, the bottlenecks only its start
  char pk[9];
  snprintf(pk, sizeof pk, "%08x", (unsigned)id);
  char u[96];
  snprintf(u, sizeof u, "%s/relais/%s", net::api_base(), pk);
  char buf[24];
  open_qr(name_of(id, buf, sizeof buf), u);
}
static void neck_cb(lv_event_t* e) { open_by_id((uint32_t)(uintptr_t)lv_event_get_user_data(e)); }
static void incident_cb(lv_event_t* e) {
  const Incident* x = (const Incident*)lv_event_get_user_data(e);
  open_card(x->pk, x->name);
}

static void build_prov(lv_obj_t* col) {
  const char* area = network_data::home_area();
  if (!area[0]) {
    ui::empty_state(col, LV_SYMBOL_GPS, "Province inconnue", "Activez le GPS ou indiquez votre position : la province vient des répéteurs proches.");
    return;
  }
  // the area became known (or changed) while this screen was up
  if (g_prov && strcmp(g_prov->area, area)) fetch_prov();
  if (g_prov && g_prov_st == OK && g_necks_blind && directory().n) {
    g_necks_blind = false;
    get("bottlenecks", on_necks, 0);
  }
  if (!g_prov || waiting(col, g_prov_st, prov_retry)) return;
  const Province& p = *g_prov;
  char s[96], v[24], t[32];
  snprintf(s, sizeof s, "PANNES À %s", area_name(p.area));
  ui::section(col, s);
  if (!p.ninc) wrap(col, "Aucune panne en cours.", ui::font_body, ui::color::ok);
  for (int i = 0; i < p.ninc; i++) {
    const Incident& x = p.inc[i];
    t[0] = 0;
    if (x.start && clock_ok() && mesh_api::now() >= x.start) fmt_ago(t, sizeof t, mesh_api::now() - x.start);
    snprintf(s, sizeof s, "%s%s%s", status_fr(x.status), t[0] ? " · " : "", t);
    v[0] = 0;
    if (x.n_cut) snprintf(v, sizeof v, "coupe %d", x.n_cut);
    row_dot(oneline(ui::row(col, LV_SYMBOL_BULLET, x.name[0] ? x.name : "Sans nom", s, v[0] ? v : nullptr, incident_cb, (void*)&x)),
            status_color(x.status));
  }
  if (p.total > p.ninc) {
    snprintf(s, sizeof s, "Et %d autres sur bemeshlink.app", p.total - p.ninc);
    wrap(col, s, ui::font_small, ui::color::text_faint);
  }
  if (!isnan(p.load) || p.nbusy || p.nsingle) ui::section(col, "GOULETS");
  if (!isnan(p.load)) {
    snprintf(v, sizeof v, "%d %%", (int)lroundf(p.load * 100));
    ui::kv_row(col, "Canal occupé", v);
  }
  for (int i = 0; i < p.nsingle; i++) {
    snprintf(s, sizeof s, "Seul chemin pour %d répéteur%s", (int)p.single[i].value, p.single[i].value >= 2 ? "s" : "");
    char buf[24];
    row_icon_color(oneline(ui::row(col, ui::icon::ROUTE, name_of(p.single[i].id, buf, sizeof buf), s, nullptr, neck_cb,
                                   (void*)(uintptr_t)p.single[i].id)), ui::color::warn);
  }
  for (int i = 0; i < p.nbusy; i++) {
    fmt_dec(v, sizeof v, p.busy[i].value * 100, 1);
    snprintf(s, sizeof s, "Émet %s %% du temps", v);
    char buf[24];
    row_icon_color(oneline(ui::row(col, ui::icon::BOLT, name_of(p.busy[i].id, buf, sizeof buf), s, nullptr, neck_cb,
                                   (void*)(uintptr_t)p.busy[i].id)), ui::color::warn);
  }
}

// ---------------------------------------------------------------- free prefix
static void on_prefix(const net::Response& r, void*) {
  bool ok = r.status == 200 && parse_prefixes(r.body.data(), r.body.size(), *g_prefix);
  g_prefix_st = ok ? OK : fail_of(r);
  refresh(V_PREFIX);
}
static void fetch_prefix() {
  if (!g_prefix) g_prefix = (Prefixes*)calloc(1, sizeof(Prefixes));
  float lat, lon;
  g_prefix_st = UNASKED;
  if (!g_prefix || !position(lat, lon)) return;
  if (net::state() != net::State::Online) { g_prefix_st = -1; return; }
  g_prefix_st = LOADING;
  char path[96];
  snprintf(path, sizeof path, "prefixes/suggest?lat=%.4f&lon=%.4f&limit=6", lat, lon);
  get(path, on_prefix, 0);
}
void open_prefix() {
  fetch_prefix();
  open_view(V_PREFIX);
}
static void prefix_retry(lv_event_t*) { fetch_prefix(); render(-1); }

static void build_prefix(lv_obj_t* col) {
  float lat, lon;
  if (!position(lat, lon)) {
    ui::empty_state(col, LV_SYMBOL_GPS, "Position inconnue", "Allez sur le lieu d’installation avec le GPS, ou indiquez la position dans Réglages.");
    return;
  }
  if (g_prefix_st == 400) {
    ui::empty_state(col, LV_SYMBOL_GPS, "Hors de la zone", "La suggestion couvre le réseau belge.");
    return;
  }
  if (g_prefix_st == UNASKED) fetch_prefix();   // the position came after the screen opened
  if (!g_prefix || waiting(col, g_prefix_st, prefix_retry)) return;
  lv_obj_t* head = reading_card(col);
  wrap(head, "Les premiers octets de la clé d’un répéteur le désignent dans les chemins. Choisissez-en un que personne n’utilise près d’ici.",
       ui::font_small, ui::color::text_dim);
  wrap(head, "Votre position, à 10 m près, est envoyée à bemeshlink.app.", ui::font_small, ui::color::text_faint);
  ui::section(col, "2 OCTETS (RECOMMANDÉ)");
  for (int i = 0; i < g_prefix->n2; i++)
    ui::kv_row(col, g_prefix->two[i].prefix, tier_fr(g_prefix->two[i].tier));
  ui::section(col, "1 OCTET");
  for (int i = 0; i < g_prefix->n1; i++) {
    const Prefix& x = g_prefix->one[i];
    char s[64], km[16];
    if (!isnan(x.km)) { fmt_km(km, sizeof km, x.km); snprintf(s, sizeof s, "%s · porteur le plus proche à %s", tier_fr(x.tier), km); }
    else snprintf(s, sizeof s, "%s", tier_fr(x.tier));
    row_icon_color(oneline(ui::row(col, ui::icon::KEY, x.prefix, s, nullptr, nullptr, nullptr)), ui::color::text_dim);
  }
}

// ---------------------------------------------------------------- QR and sharing
void open_qr(const char* title, const char* what) {
  snprintf(g_qr_title, sizeof g_qr_title, "%s", title);
  cut_utf8(g_qr_title, 26);
  snprintf(g_qr, sizeof g_qr, "%s", what);
  open_view(V_QR);
}

static void build_qr(lv_obj_t* col) {
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(col, 4, 0);
  lv_obj_set_style_pad_row(col, 2, 0);
  ui::qr(col, g_qr, 150);
  lv_obj_t* l = wrap(col, g_qr, ui::font_small, ui::color::text_dim);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_height(l, lv_font_get_line_height(ui::font_small));
}

static char g_share[200];
static uint8_t g_share_slot[8];
static char g_share_name[32];

static void share_confirmed(bool yes, void* ctx) {
  if (!yes) return;
  bool ok = mesh_api::send_channel((uint8_t)(uintptr_t)ctx, g_share);
  ui::toast(ok ? "Envoyé" : "Envoi impossible", ok ? ui::Toast::Ok : ui::Toast::Error);
}
static void share_picked(int i, void*) {
  if (i < 0) return;
  mesh_api::Channel c;
  uint8_t slot = g_share_slot[i];
  for (int k = 0; k < mesh_api::channel_count(); k++)
    if (mesh_api::channel_at(k, c) && c.idx == slot) snprintf(g_share_name, sizeof g_share_name, "%s", c.name);
  static char q[280];
  snprintf(q, sizeof q, "Visible par tous sur %s :\n%s", g_share_name, g_share);
  ui::confirm("Envoyer ce message ?", q, "Envoyer", share_confirmed, (void*)(uintptr_t)slot);
}

void share(const char* msg) {
  snprintf(g_share, sizeof g_share, "%s", msg);
  cut_utf8(g_share, 135);   // MeshCore carries 160 bytes, the sender's name included
  static mesh_api::Channel ch[6];
  static ui::MenuItem items[6];
  int n = 0;
  for (int i = 0; i < mesh_api::channel_count() && n < 6; i++) {
    if (!mesh_api::channel_at(i, ch[n])) continue;
    items[n] = {ui::icon::HASH, ch[n].name, false};
    g_share_slot[n] = ch[n].idx;
    n++;
  }
  if (!n) { ui::toast("Aucun canal configuré", ui::Toast::Warn); return; }
  ui::menu("Partager dans", items, n, share_picked, nullptr);
}

// ---------------------------------------------------------------- dispatch
const char* pages_title(View v) {
  switch (v) {
    case V_WATCH: return "Mes répéteurs";
    case V_PROV: return "Ma province";
    case V_PREFIX: return "Préfixe libre";
    case V_CARD: return "Répéteur";
    case V_BEMESH: return "#BEmesh";
    default: return g_qr_title;
  }
}

void pages_build(View v, lv_obj_t* col) {
  switch (v) {
    case V_WATCH: build_watch(col); poll_watch(60000); break;
    case V_PROV: build_prov(col); break;
    case V_PREFIX: build_prefix(col); break;
    case V_CARD: build_card(col); break;
    case V_BEMESH: build_bemesh(col); break;
    case V_QR: build_qr(col); break;
    default: break;
  }
}
}  // namespace netapp
