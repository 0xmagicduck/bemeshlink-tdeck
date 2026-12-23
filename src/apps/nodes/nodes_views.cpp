// Nœuds: contact detail, my card, QR share, remote status, trace route and login.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "nodes_ui.h"
#include "nodes_mesh.h"
#include "core/sys.h"

using mesh_api::Contact;

namespace nodes {

enum ReqState : uint8_t { R_IDLE, R_WAIT, R_OK, R_FAIL, R_TIMEOUT, R_BAD };

static struct { ReqState st; uint32_t token; uint8_t key[32]; RemoteStatus data; } g_sreq;
static struct {
  ReqState st; uint8_t key[32]; uint32_t tag, sent, timeout, rtt;
  nodes_mesh::TraceErr err; TraceResult res;
} g_treq;
static struct { ReqState st; uint32_t token; bool admin; char pw[16]; uint8_t key[32]; } g_lreq;
static lv_obj_t* g_pw_ta;
static struct { ReqState st; uint32_t token; uint8_t key[32]; int n; Reading r[12]; } g_mreq;   // telemetry
static struct { ReqState st; uint32_t token; uint8_t key[32]; } g_preq;                         // path discovery
static uint8_t g_admin_key[32];   // last repeater / room that accepted an admin login
static bool g_admin;

static bool admin_of(const uint8_t* key) { return g_admin && !memcmp(g_admin_key, key, 32); }

static void refresh_if(View v) { if (g_root && g_view == v) go(v); }

// ---------------------------------------------------------------- small pieces
static lv_obj_t* body(lv_obj_t* root, int gap = 6) {
  lv_obj_t* col = ui::column(root);
  lv_obj_set_style_pad_row(col, gap, 0);
  return col;
}

static lv_obj_t* fixed_button(lv_obj_t* parent, const char* text, bool primary, lv_event_cb_t cb) {
  lv_obj_t* b = ui::button(parent, text, primary, cb, nullptr);
  lv_obj_set_style_pad_hor(b, 6, 0);
  return b;
}

// Key/value line inside an info card.
// focusable: the trackball can walk (and scroll) through read-only screens.
static void info_line(lv_obj_t* card, const char* k, const char* v, bool focusable = false) {
  lv_obj_t* row = lv_obj_create(card);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
  if (focusable) {
    lv_obj_set_style_pad_ver(row, 3, 0);
    lv_obj_set_style_pad_hor(row, 4, 0);
    lv_obj_set_style_margin_hor(row, -4, 0);
    lv_obj_set_style_radius(row, 5, 0);
    focus_ring(row);
    lv_group_add_obj(ui::group(), row);
  }
  label(row, k, ui::font_small, ui::color::text_faint);
  lv_obj_t* val = label(row, v, ui::font_small, *k ? ui::color::text : ui::color::text_dim);
  lv_obj_align(val, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, 0);
}

static lv_obj_t* info_card(lv_obj_t* parent) {
  lv_obj_t* c = ui::card(parent);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(c, 6, 0);
  lv_obj_set_style_pad_hor(c, 10, 0);
  return c;
}

static void fmt_int(uint32_t v, char* out, size_t n) {   // 48 211
  if (v >= 1000000) snprintf(out, n, "%u %03u %03u", (unsigned)(v / 1000000), (unsigned)(v / 1000 % 1000), (unsigned)(v % 1000));
  else if (v >= 1000) snprintf(out, n, "%u %03u", (unsigned)(v / 1000), (unsigned)(v % 1000));
  else snprintf(out, n, "%u", (unsigned)v);
}

static void fmt_dec(float v, int places, const char* unit, char* out, size_t n) {   // 7,3 dB
  char b[24];
  snprintf(b, sizeof b, "%.*f", places, v);
  for (char* p = b; *p; p++) if (*p == '.') *p = ',';
  snprintf(out, n, "%s%s%s", b, unit && *unit ? " " : "", unit ? unit : "");
}

static void fmt_snr(float snr, char* out, size_t n) {   // +7,3 dB
  char v[16];
  fmt_dec(snr, 1, "dB", v, sizeof v);
  snprintf(out, n, "%s%s", snr > 0 ? "+" : "", v);
}

static lv_color_t snr_color(float snr) {
  return snr >= 3 ? ui::color::ok : snr >= -5 ? ui::color::warn : ui::color::danger;
}

static void key_hex(char* out) { to_hex(g_key, 32, out); }

// ---------------------------------------------------------------- detail
static void on_write(lv_event_t*) {
  char a[80], h[65];
  key_hex(h);
  snprintf(a, sizeof a, "dm:%s", h);
  ui::open("messages", a);
}
static void on_map(lv_event_t*) {
  Contact c;
  if (!find_contact(g_key, c) || !has_pos(c)) return;
  char a[48];
  snprintf(a, sizeof a, "at:%.6f,%.6f", c.lat_e6 / 1e6, c.lon_e6 / 1e6);
  ui::open("map", a);
}
static void open_about(const char* app, const char* prefix) {
  char a[80], h[65];
  key_hex(h);
  snprintf(a, sizeof a, "%s:%s", prefix, h);
  ui::open(app, a);
}
static void on_sheet(lv_event_t*) { open_about("network", "rep"); }
static void on_merle(lv_event_t*) { open_about("merle", "relay"); }
static void on_status(lv_event_t*) {
  // mesh_api hands a reply to the oldest pending request for that node: keep waiting on it.
  if (g_sreq.st != R_WAIT || memcmp(g_sreq.key, g_key, 32)) g_sreq.st = R_IDLE;
  go(V_STATUS);
}
static void on_trace(lv_event_t*) { g_treq.st = R_IDLE; go(V_TRACE); }
static void on_login(lv_event_t*) {
  if (memcmp(g_lreq.key, g_key, 32)) { g_lreq.st = R_IDLE; g_lreq.pw[0] = 0; memcpy(g_lreq.key, g_key, 32); }
  if (g_lreq.st != R_WAIT) g_lreq.st = R_IDLE;
  go(V_LOGIN);
}
static void on_share(lv_event_t*) { go(V_QR); }
static void on_telemetry(lv_event_t*) {
  if (g_mreq.st != R_WAIT || memcmp(g_mreq.key, g_key, 32)) g_mreq.st = R_IDLE;
  go(V_TELEMETRY);
}
static void on_path(lv_event_t*) {
  if (g_preq.st != R_WAIT || memcmp(g_preq.key, g_key, 32)) g_preq.st = R_IDLE;
  go(V_PATH);
}
static void on_console(lv_event_t*) { go(V_CONSOLE); }

static void on_fav(lv_event_t* e) {
  lv_obj_t* sw = lv_event_get_target_obj(e);
  bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
  if (!mesh_api::contact_set_favourite(g_key, on)) ui::toast("Impossible de modifier ce nœud", ui::Toast::Error);
}

static void on_reset_path(lv_event_t*) {
  if (mesh_api::contact_reset_path(g_key)) {
    ui::toast("Chemin oublié : le prochain envoi partira en diffusion", ui::Toast::Ok);
    go(V_DETAIL);
  }
}

static void on_delete_confirmed(bool yes, void*) {
  if (!yes) return;
  if (mesh_api::contact_remove(g_key)) {
    ui::toast("Nœud supprimé", ui::Toast::Ok);
    if (g_root) go(V_LIST);
  } else {
    ui::toast("Suppression impossible", ui::Toast::Error);
  }
}
static void on_delete(lv_event_t*) {
  Contact c;
  if (!find_contact(g_key, c)) return;
  char t[96];
  snprintf(t, sizeof t, "%s disparaîtra de vos contacts jusqu’à sa prochaine annonce.", c.name);
  ui::confirm("Supprimer ce nœud ?", t, "Supprimer", on_delete_confirmed, nullptr, true);
}

struct Action { const char* label; const char* row; const char* icon; lv_event_cb_t cb; };

static void build_detail(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) {
    ui::header(root, "Nœud");
    ui::empty_state(body(root), LV_SYMBOL_WARNING, "Ce nœud n’est plus dans vos contacts", "Il a peut-être été supprimé.");
    return;
  }
  ui::header(root, c.name, type_label(c.type));
  lv_obj_t* col = body(root, 8);
  uint32_t now = mesh_api::now();
  Origin me = my_origin();

  // Hero: who, how far, which way.
  lv_obj_t* hero = lv_obj_create(col);
  lv_obj_remove_style_all(hero);
  lv_obj_set_size(hero, lv_pct(100), 56);
  lv_obj_remove_flag(hero, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* av = avatar(hero, c, 44);
  lv_obj_align(av, LV_ALIGN_LEFT_MID, 2, 0);
  char hops[16], ago[24], line[48], fp[24];
  const char* p = path_label(c.path_len, hops, sizeof hops);
  lv_obj_t* l1 = label(hero, c.path_len < 0 ? "Chemin inconnu" : p, ui::font_body, ui::color::text);
  lv_obj_set_pos(l1, 56, 1);
  fmt_ago(now, c.last_heard, ago, sizeof ago);
  snprintf(line, sizeof line, *ago ? "Entendu %s" : "Jamais entendu", ago);
  lv_obj_t* l2 = label(hero, line, ui::font_small, ui::color::text_dim);
  lv_obj_set_pos(l2, 56, 19);
  fingerprint(c.pub_key, fp, sizeof fp);
  lv_obj_t* l3 = label(hero, fp, ui::font_mono, ui::color::text_faint);
  lv_obj_set_pos(l3, 56, 37);
  if (me.valid && has_pos(c)) {
    double lat = c.lat_e6 / 1e6, lon = c.lon_e6 / 1e6, b = bearing_deg(me.lat, me.lon, lat, lon);
    char dist[16];
    fmt_distance(distance_m(me.lat, me.lon, lat, lon), dist, sizeof dist);
    lv_obj_t* d = label(hero, dist, ui::font_title, ui::color::text);
    lv_obj_align(d, LV_ALIGN_TOP_RIGHT, -4, 2);
    lv_obj_t* cd = label(hero, cardinal_long(b), ui::font_small, ui::color::text_dim);
    lv_obj_align(cd, LV_ALIGN_TOP_RIGHT, -4, 26);
    lv_obj_t* ar = arrow(hero, 24, b, ui::color::accent);
    lv_obj_align_to(ar, d, LV_ALIGN_OUT_LEFT_MID, -8, 10);
  }

  // Actions, most useful first for this kind of node; the first three become buttons.
  Action all[10];
  int n = 0;
  bool can_status = c.type == mesh_api::TYPE_REPEATER || c.type == mesh_api::TYPE_ROOM;
  if (can_status && admin_of(c.pub_key)) all[n++] = {"Console", "Console d’administration", LV_SYMBOL_KEYBOARD, on_console};
  if (c.type == mesh_api::TYPE_CHAT) all[n++] = {"Écrire", "Écrire un message", LV_SYMBOL_ENVELOPE, on_write};
  if (c.type == mesh_api::TYPE_SENSOR) all[n++] = {"Mesures", "Demander les mesures", ui::icon::THERMO, on_telemetry};
  if (c.type == mesh_api::TYPE_ROOM) {
    all[n++] = {"Connexion", "Se connecter", LV_SYMBOL_KEYBOARD, on_login};
    all[n++] = {"Écrire", "Ouvrir le salon", LV_SYMBOL_ENVELOPE, on_write};
  }
  if (can_status) all[n++] = {"Statut", "Demander le statut", LV_SYMBOL_BARS, on_status};
  if (c.type == mesh_api::TYPE_REPEATER || c.path_len > 0)
    all[n++] = {"Tracer", "Tracer la route", LV_SYMBOL_SHUFFLE, on_trace};
  if (has_pos(c)) all[n++] = {"Carte", "Voir sur la carte", LV_SYMBOL_GPS, on_map};
  if (c.type == mesh_api::TYPE_REPEATER) all[n++] = {"Connexion", "Se connecter", LV_SYMBOL_KEYBOARD, on_login};
  if (c.type != mesh_api::TYPE_SENSOR) all[n++] = {"Mesures", "Demander les mesures", ui::icon::THERMO, on_telemetry};
  all[n++] = {"Chemin", "Voir le chemin", ui::icon::ROUTE, on_path};
  if (c.type == mesh_api::TYPE_REPEATER) {
    all[n++] = {"Fiche", "Fiche sur bemeshlink.app", LV_SYMBOL_EYE_OPEN, on_sheet};
    all[n++] = {"Merle", "Demander à Merle", ui::icon::QUESTION, on_merle};
  }
  all[n++] = {"Partager", "Partager le contact", LV_SYMBOL_UPLOAD, on_share};

  int nb = n < 3 ? n : 3;
  lv_obj_t* btns = hstack(col, 6);
  lv_obj_set_width(btns, lv_pct(100));
  lv_obj_t* first = nullptr;
  for (int i = 0; i < nb; i++) {
    lv_obj_t* b = fixed_button(btns, all[i].label, i == 0, all[i].cb);
    lv_obj_set_flex_grow(b, 1);
    if (!first) first = b;
  }

  // Facts.
  lv_obj_t* card = info_card(col);
  char v[64];
  if (c.last_advert > 1700000000u) {
    time_t t = c.last_advert;
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(v, sizeof v, "%02d/%02d à %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
  } else {
    snprintf(v, sizeof v, "horloge non réglée");
  }
  info_line(card, "Dernière annonce", v);
  if (c.path_len < 0) snprintf(v, sizeof v, "Diffusion (aucun chemin appris)");
  else if (c.path_len == 0) snprintf(v, sizeof v, "Direct, à portée radio");
  else snprintf(v, sizeof v, "Direct via %d répéteur%s", c.path_len, c.path_len > 1 ? "s" : "");
  info_line(card, "Chemin", v);
  if (has_pos(c)) {
    char la[16], lo[16];
    fmt_dec(c.lat_e6 / 1e6, 5, "", la, sizeof la);
    fmt_dec(c.lon_e6 / 1e6, 5, "", lo, sizeof lo);
    snprintf(v, sizeof v, "%s, %s", la, lo);
  } else {
    snprintf(v, sizeof v, "non partagée");
  }
  info_line(card, "Position", v);
  char hex[65], k[80];
  to_hex(c.pub_key, 32, hex);
  snprintf(k, sizeof k, "%.8s %.8s %.8s %.8s\n%.8s %.8s %.8s %.8s", hex, hex + 8, hex + 16, hex + 24,
           hex + 32, hex + 40, hex + 48, hex + 56);
  label(card, "Clé publique", ui::font_small, ui::color::text_faint);
  lv_obj_t* kl = label(card, k, ui::font_mono, ui::color::text_dim);
  lv_obj_set_style_text_line_space(kl, 3, 0);

  // Everything else.
  ui::section(col, "GÉRER");
  ui::toggle(col, "Favori", c.favourite, on_fav, nullptr);
  for (int i = nb; i < n; i++) ui::row(col, all[i].icon, all[i].row, nullptr, nullptr, all[i].cb, nullptr);
  if (c.path_len >= 0)
    ui::row(col, LV_SYMBOL_REFRESH, "Oublier le chemin", "Le prochain envoi partira en diffusion", nullptr, on_reset_path, nullptr);
  lv_obj_t* del = ui::row(col, LV_SYMBOL_TRASH, "Supprimer", nullptr, nullptr, on_delete, nullptr);
  lv_obj_set_style_text_color(lv_obj_get_child(del, 0), ui::color::danger, 0);
  lv_obj_set_style_text_color(lv_obj_get_child(lv_obj_get_child(del, 1), 0), ui::color::danger, 0);
  if (first) kfocus(first);
}

// ---------------------------------------------------------------- my card / share
static void on_advert_local(lv_event_t*) {
  mesh_api::send_advert(false);
  ui::toast("Annonce envoyée aux nœuds à portée", ui::Toast::Ok);
}
static void on_advert_flood(lv_event_t*) {
  mesh_api::send_advert(true);
  ui::toast("Annonce envoyée à tout le réseau", ui::Toast::Ok);
}
static void on_share_air(lv_event_t*) {
  if (nodes_mesh::share_zero_hop(g_key)) ui::toast("Contact diffusé aux nœuds à portée", ui::Toast::Ok);
  else ui::toast("Envoi impossible pour l’instant", ui::Toast::Error);
}

static void qr_screen(lv_obj_t* root, bool me) {
  char name[32];
  uint8_t key[32];
  uint8_t type = mesh_api::TYPE_CHAT;
  if (me) {
    mesh_api::SelfInfo s = mesh_api::self();
    snprintf(name, sizeof name, "%s", s.name);
    memcpy(key, s.pub_key, 32);
    ui::header(root, "Ma carte");
  } else {
    Contact c;
    if (!find_contact(g_key, c)) { go(V_LIST); return; }
    snprintf(name, sizeof name, "%s", c.name);
    memcpy(key, c.pub_key, 32);
    type = c.type;
    ui::header(root, "Partager le contact");
  }
  lv_obj_t* area = lv_obj_create(root);
  lv_obj_remove_style_all(area);
  lv_obj_set_width(area, lv_pct(100));
  lv_obj_set_flex_grow(area, 1);
  lv_obj_set_style_pad_all(area, 8, 0);
  lv_obj_remove_flag(area, LV_OBJ_FLAG_SCROLLABLE);

  // Light tile so the code keeps a quiet zone on the dark theme.
  lv_obj_t* tile = lv_obj_create(area);
  lv_obj_remove_style_all(tile);
  lv_obj_set_size(tile, 166, 166);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(tile, ui::color::paper, 0);
  lv_obj_set_style_radius(tile, 10, 0);
  lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_align(tile, LV_ALIGN_LEFT_MID, 0, 0);
  char uri[256];   // a 31-byte name fully percent-encoded needs ~210
  int len = contact_uri(name, key, type, uri, sizeof uri);
  lv_obj_t* qr = lv_qrcode_create(tile);
  lv_qrcode_set_size(qr, 150);
  lv_qrcode_set_dark_color(qr, lv_color_black());
  lv_qrcode_set_light_color(qr, ui::color::paper);
  if (len > 0) lv_qrcode_update(qr, uri, len);
  lv_obj_center(qr);

  lv_obj_t* side = vstack(area, 0);
  lv_obj_set_size(side, ui::W - 16 - 166 - 12, lv_pct(100));
  lv_obj_align(side, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_t* nm = label(side, name, ui::font_body, ui::color::text);
  lv_obj_set_width(nm, lv_pct(100));
  lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
  char fp[24];
  fingerprint(key, fp, sizeof fp);
  fp[14] = 0;   // three groups fit the column
  lv_obj_t* f = label(side, fp, ui::font_mono, ui::color::text_faint);
  lv_obj_set_style_margin_top(f, 4, 0);
  lv_obj_t* hint = label(side, me ? "Scannez avec l’app MeshCore pour m’ajouter." : "Scannez avec l’app MeshCore pour l’ajouter.",
                         ui::font_small, ui::color::text_dim);
  lv_obj_set_width(hint, lv_pct(100));
  lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_margin_top(hint, 8, 0);
  lv_obj_t* spacer = lv_obj_create(side);
  lv_obj_remove_style_all(spacer);
  lv_obj_set_flex_grow(spacer, 1);
  lv_obj_set_width(spacer, 1);
  if (me) {
    label(side, "M’ANNONCER", ui::font_small, ui::color::text_faint);
    lv_obj_t* row = hstack(side, 6);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_style_margin_top(row, 4, 0);
    lv_obj_t* b1 = fixed_button(row, "Autour", false, on_advert_local);
    lv_obj_t* b2 = fixed_button(row, "Partout", true, on_advert_flood);
    lv_obj_set_flex_grow(b1, 1);
    lv_obj_set_flex_grow(b2, 1);
    kfocus(b2);
  } else {
    lv_obj_t* b = fixed_button(side, "Diffuser par radio", true, on_share_air);
    lv_obj_set_width(b, lv_pct(100));
    kfocus(b);
  }
}

// ---------------------------------------------------------------- status
static void status_cb(bool ok, const uint8_t* d, int len, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_sreq.token || g_sreq.st != R_WAIT) return;
  g_sreq.st = !ok ? R_TIMEOUT : parse_status(d, len, g_sreq.data) ? R_OK : R_BAD;
  refresh_if(V_STATUS);
}

static void status_start() {
  g_sreq.token++;
  memcpy(g_sreq.key, g_key, 32);
  g_sreq.st = R_WAIT;
  if (!nodes_mesh::request_status(g_key, status_cb, (void*)(uintptr_t)g_sreq.token)) g_sreq.st = R_FAIL;
}
static void on_status_again(lv_event_t*) { status_start(); go(V_STATUS); }

static lv_obj_t* tile(lv_obj_t* parent, const char* caption, const char* value, lv_color_t vc) {
  lv_obj_t* t = ui::card(parent);
  lv_obj_set_flex_grow(t, 1);
  lv_obj_set_style_pad_all(t, 6, 0);
  lv_obj_set_style_pad_left(t, 8, 0);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(t, 1, 0);
  lv_obj_t* v = label(t, value, ui::font_title, vc);
  lv_label_set_long_mode(v, LV_LABEL_LONG_CLIP);
  label(t, caption, ui::font_small, ui::color::text_dim);
  return t;
}

static void failure(lv_obj_t* col, const char* title, const char* hint, const char* retry, lv_event_cb_t cb,
                    const char* alt, lv_event_cb_t alt_cb) {
  lv_obj_t* box = ui::empty_state(col, LV_SYMBOL_WARNING, title, hint);
  lv_obj_set_style_pad_top(box, 14, 0);
  lv_obj_t* row = hstack(box, 8);
  lv_obj_set_style_margin_top(row, 10, 0);
  if (alt) ui::button(row, alt, false, alt_cb, nullptr);
  kfocus(ui::button(row, retry, true, cb, nullptr));
}

static void build_status(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) { go(V_LIST); return; }
  if (g_sreq.st == R_IDLE || memcmp(g_sreq.key, g_key, 32)) status_start();
  ui::header(root, c.name, "Statut");
  lv_obj_t* col = body(root, 6);
  bool room = c.type == mesh_api::TYPE_ROOM;
  const char* who = room ? "salon" : "répéteur";
  char t[120];
  switch (g_sreq.st) {
    case R_WAIT:
      busy(col, room ? "Interrogation du salon…" : "Interrogation du répéteur…", "La réponse arrive en quelques secondes.");
      return;
    case R_FAIL:
      failure(col, "Demande impossible", "Trop de demandes en attente. Réessayez dans un instant.", "Réessayer",
              on_status_again, nullptr, nullptr);
      return;
    case R_TIMEOUT:
      snprintf(t, sizeof t, "Le %s est peut-être hors de portée, ou attend une connexion.", who);
      failure(col, "Pas de réponse", t, "Réessayer", on_status_again, "Se connecter", on_login);
      return;
    case R_BAD:
      failure(col, "Réponse illisible", "Le format de ce statut n’est pas reconnu.", "Réessayer", on_status_again, nullptr, nullptr);
      return;
    default: break;
  }
  const RemoteStatus& s = g_sreq.data;
  char up[24], batt[16], noise[16];
  fmt_duration(s.uptime_secs, up, sizeof up);
  fmt_dec(s.batt_mv / 1000.f, 2, "V", batt, sizeof batt);
  snprintf(noise, sizeof noise, "%d dBm", s.noise_floor);
  lv_obj_t* tiles = hstack(col, 6);
  lv_obj_set_width(tiles, lv_pct(100));
  tile(tiles, "En service", up, ui::color::text);
  tile(tiles, "Batterie", batt, s.batt_mv && s.batt_mv < 3500 ? ui::color::warn : ui::color::text);
  tile(tiles, "Bruit de fond", noise, ui::color::text);

  lv_obj_t* card = info_card(col);
  char v[96], a[24], b[24];
  fmt_dec(s.last_snr, 1, "dB", a, sizeof a);
  snprintf(v, sizeof v, "%d dBm · SNR %s", s.last_rssi, a);
  info_line(card, "Dernier paquet reçu", v, true);
  fmt_duration(s.air_secs, a, sizeof a);
  if (s.uptime_secs) {
    fmt_dec(100.f * s.air_secs / s.uptime_secs, 1, "%", b, sizeof b);
    snprintf(v, sizeof v, "%s · %s du temps", a, b);
  } else {
    snprintf(v, sizeof v, "%s", a);
  }
  info_line(card, "Temps d’émission", v, true);
  if (s.repeater_ext) {
    fmt_duration(s.rx_air_secs, a, sizeof a);
    info_line(card, "Temps de réception", a, true);
  }
  fmt_int(s.n_recv, a, sizeof a);
  info_line(card, "Paquets reçus", a, true);
  fmt_int(s.recv_flood, a, sizeof a); fmt_int(s.recv_direct, b, sizeof b);
  snprintf(v, sizeof v, "%s diffusion · %s direct", a, b);
  info_line(card, "", v);
  fmt_int(s.n_sent, a, sizeof a);
  info_line(card, "Paquets émis", a, true);
  fmt_int(s.sent_flood, a, sizeof a); fmt_int(s.sent_direct, b, sizeof b);
  snprintf(v, sizeof v, "%s diffusion · %s direct", a, b);
  info_line(card, "", v);
  fmt_int(s.flood_dups, a, sizeof a); fmt_int(s.direct_dups, b, sizeof b);
  snprintf(v, sizeof v, "%s diffusion · %s direct", a, b);
  info_line(card, "Doublons ignorés", v, true);
  if (room) {
    fmt_int(s.posted, a, sizeof a); fmt_int(s.post_push, b, sizeof b);
    snprintf(v, sizeof v, "%s publiés · %s distribués", a, b);
    info_line(card, "Messages du salon", v, true);
  }
  snprintf(v, sizeof v, "%u", (unsigned)s.tx_queue);
  info_line(card, "File d’émission", v, true);
  if (s.repeater_ext) {
    fmt_int(s.recv_errors, a, sizeof a);
    info_line(card, "Erreurs de réception", a, true);
  }
  if (s.err_events) {
    snprintf(v, sizeof v, "%u", (unsigned)s.err_events);
    info_line(card, "Incidents signalés", v, true);
  }
  lv_obj_t* again = ui::button(col, "Actualiser", false, on_status_again, nullptr);
  lv_obj_set_width(again, lv_pct(100));
  kfocus(lv_group_get_obj_by_index(ui::group(), 0));
}

// ---------------------------------------------------------------- trace
static void trace_start() {
  memcpy(g_treq.key, g_key, 32);
  g_treq.err = nodes_mesh::trace(g_key, g_treq.tag, g_treq.timeout);
  g_treq.st = g_treq.err == nodes_mesh::TRACE_OK ? R_WAIT : R_FAIL;
  g_treq.sent = sys::millis();
}
static void on_trace_again(lv_event_t*) { trace_start(); go(V_TRACE); }

static void hop_name(const uint8_t* hash, int len, char* out, size_t n) {
  // Short hashes collide: name a hop only when one repeater (or room) has that prefix.
  Contact c;
  char h[8], name[32];
  int found = 0;
  for (int i = 0, cnt = nodes_mesh::contact_count(); i < cnt; i++)
    if (nodes_mesh::contact_at(i, c) && (c.type == mesh_api::TYPE_REPEATER || c.type == mesh_api::TYPE_ROOM) &&
        !memcmp(c.pub_key, hash, len)) {
      snprintf(name, sizeof name, "%s", c.name);
      found++;
    }
  to_hex(hash, len, h);
  if (found == 1) snprintf(out, n, "%s", name);
  else snprintf(out, n, found ? "Répéteur %s (%d possibles)" : "Répéteur %s", h, found);
}

static void trace_step(lv_obj_t* list, const char* name, const char* hash, bool has_snr, float snr, bool end, bool last) {
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), 26);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(r, 6, 0);
  focus_ring(r);
  lv_group_add_obj(ui::group(), r);
  if (!last) {   // rail to the next stop
    lv_obj_t* rail = lv_obj_create(r);
    lv_obj_remove_style_all(rail);
    lv_obj_set_size(rail, 2, 26);
    lv_obj_set_style_bg_opa(rail, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(rail, ui::color::line, 0);
    lv_obj_set_pos(rail, 10, 13);
  }
  lv_obj_t* dot = lv_obj_create(r);
  lv_obj_remove_style_all(dot);
  lv_obj_set_size(dot, end ? 12 : 10, end ? 12 : 10);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(dot, end ? ui::color::accent : ui::color::bg, 0);
  lv_obj_set_style_border_width(dot, end ? 0 : 2, 0);
  lv_obj_set_style_border_color(dot, has_snr ? snr_color(snr) : ui::color::line, 0);
  if (end) lv_obj_set_style_bg_color(dot, ui::color::on_accent, LV_STATE_USER_1);   // yellow on a focused row
  lv_obj_set_style_border_color(dot, ui::color::on_accent, LV_STATE_USER_1);
  lv_obj_align(dot, LV_ALIGN_LEFT_MID, end ? 5 : 6, 0);
  lv_obj_t* nm = label(r, name, ui::font_body, end ? ui::color::text : ui::color::text);
  lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
  lv_obj_set_width(nm, 170);
  lv_obj_align(nm, LV_ALIGN_LEFT_MID, 26, 0);
  if (hash) {
    lv_obj_t* hl = label(r, hash, ui::font_mono, ui::color::text_faint);
    lv_obj_align(hl, LV_ALIGN_RIGHT_MID, -70, 0);
  }
  if (has_snr) {
    char v[16];
    fmt_snr(snr, v, sizeof v);
    lv_obj_t* s = label(r, v, ui::font_small, snr_color(snr));
    lv_obj_align(s, LV_ALIGN_RIGHT_MID, -4, 0);
  }
}

static void build_trace(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) { go(V_LIST); return; }
  if (g_treq.st == R_IDLE || memcmp(g_treq.key, g_key, 32)) trace_start();
  ui::header(root, c.name, "Route");
  lv_obj_t* col = body(root, 6);
  char t[120];
  if (g_treq.st == R_FAIL) {
    switch (g_treq.err) {
      case nodes_mesh::TRACE_NO_PATH:
        failure(col, "Chemin encore inconnu",
                "Envoyez-lui un message ou attendez sa prochaine annonce : le chemin direct sera appris.",
                "Réessayer", on_trace_again, nullptr, nullptr);
        break;
      case nodes_mesh::TRACE_NOTHING:
        failure(col, "À portée directe", "Aucun répéteur entre vous : il n’y a pas de route à tracer.",
                "Réessayer", on_trace_again, nullptr, nullptr);
        break;
      case nodes_mesh::TRACE_TOO_LONG:
        failure(col, "Route trop longue", "Ce chemin dépasse ce qu’une trace peut transporter.", "Réessayer",
                on_trace_again, nullptr, nullptr);
        break;
      default:
        failure(col, "Envoi impossible", "La radio est occupée. Réessayez dans un instant.", "Réessayer",
                on_trace_again, nullptr, nullptr);
    }
    return;
  }
  if (g_treq.st == R_WAIT) {
    snprintf(t, sizeof t, "Chaque répéteur ajoute le signal qu’il a reçu. Délai maximal : %u s.",
             (unsigned)(g_treq.timeout / 1000));
    busy(col, "Trace en route…", t);
    return;
  }
  if (g_treq.st == R_TIMEOUT) {
    failure(col, "La trace n’est pas revenue",
            "Un répéteur du chemin ne répond plus, ou le chemin a changé. Oubliez-le pour en apprendre un nouveau.",
            "Réessayer", on_trace_again, "Oublier le chemin", on_reset_path);
    return;
  }
  const TraceResult& r = g_treq.res;
  float worst = r.snr[0];
  for (int i = 1; i <= r.hops; i++) if (r.snr[i] < worst) worst = r.snr[i];
  char a[16], b[16];
  fmt_dec(g_treq.rtt / 1000.f, 1, "s", a, sizeof a);
  fmt_snr(worst, b, sizeof b);
  lv_obj_t* sum = hstack(col, 6);
  lv_obj_set_width(sum, lv_pct(100));
  snprintf(t, sizeof t, "%d", r.hops + 1);
  tile(sum, "Liaisons", t, ui::color::text);
  tile(sum, "Aller-retour", a, ui::color::text);
  tile(sum, "Pire liaison", b, snr_color(worst));

  lv_obj_t* steps = vstack(col, 0);
  lv_obj_set_width(steps, lv_pct(100));
  trace_step(steps, "Moi", nullptr, false, 0, true, false);
  for (int i = 0; i < r.hops; i++) {
    char nm[40], hx[8];
    hop_name(r.hashes + i * r.hash_bytes, r.hash_bytes, nm, sizeof nm);
    to_hex(r.hashes + i * r.hash_bytes, r.hash_bytes, hx);
    trace_step(steps, nm, hx, true, r.snr[i], false, false);
  }
  trace_step(steps, "Moi", nullptr, true, r.snr[r.hops], true, true);
  if (c.type != mesh_api::TYPE_REPEATER) {   // rooms and sensors don't relay by default
    lv_obj_t* n = label(col, c.type == mesh_api::TYPE_ROOM ? "Un salon ne relaie pas : la trace fait demi-tour au dernier répéteur."
                                                           : "Ce nœud ne relaie pas : la trace fait demi-tour au dernier répéteur.",
                        ui::font_small, ui::color::text_faint);
    lv_obj_set_width(n, lv_pct(100));
    lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
  }
  lv_obj_t* again = ui::button(col, "Relancer", false, on_trace_again, nullptr);
  lv_obj_set_width(again, lv_pct(100));
  kfocus(lv_group_get_obj_by_index(ui::group(), 0));
}

// ---------------------------------------------------------------- login
static void login_cb(bool ok, bool admin, bool timed_out, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_lreq.token || g_lreq.st != R_WAIT) return;
  g_lreq.st = ok ? R_OK : timed_out ? R_TIMEOUT : R_FAIL;
  g_lreq.admin = admin;
  if (ok) { g_admin = admin; memcpy(g_admin_key, g_lreq.key, 32); }
  if (ok && !(g_root && g_view == V_LOGIN)) ui::toast(admin ? "Connecté en administrateur" : "Connecté", ui::Toast::Ok);
  refresh_if(V_LOGIN);
}

static void on_login_submit(lv_event_t*) {
  if (g_lreq.st == R_WAIT) return;
  if (g_pw_ta) snprintf(g_lreq.pw, sizeof g_lreq.pw, "%s", lv_textarea_get_text(g_pw_ta));
  memcpy(g_lreq.key, g_key, 32);
  g_lreq.token++;
  g_lreq.st = R_WAIT;
  if (!nodes_mesh::login(g_key, g_lreq.pw, login_cb, (void*)(uintptr_t)g_lreq.token)) g_lreq.st = R_BAD;
  go(V_LOGIN);
}

static void build_login(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) { go(V_LIST); return; }
  bool room = c.type == mesh_api::TYPE_ROOM;
  ui::header(root, c.name, "Connexion");
  lv_obj_t* col = body(root, 8);
  lv_obj_set_style_pad_hor(col, 10, 0);
  lv_obj_set_style_pad_top(col, 12, 0);
  if (g_lreq.st == R_OK) {
    lv_obj_t* box = ui::empty_state(col, LV_SYMBOL_OK, g_lreq.admin ? "Connecté en administrateur" : "Connecté",
                                    room ? "Le salon vous envoie désormais ses nouveaux messages."
                                         : "Vous pouvez maintenant demander son statut.");
    lv_obj_set_style_text_color(lv_obj_get_child(box, 0), ui::color::ok, 0);
    lv_obj_t* row = hstack(box, 8);
    lv_obj_set_style_margin_top(row, 10, 0);
    lv_obj_t* main = room ? ui::button(row, "Ouvrir le salon", true, on_write, nullptr)
                          : ui::button(row, "Voir le statut", !g_lreq.admin, on_status, nullptr);
    if (g_lreq.admin) {
      lv_obj_t* con = ui::button(row, "Console", !room, on_console, nullptr);
      if (!room) main = con;
    }
    kfocus(main);
    return;
  }
  label(col, "Mot de passe", ui::font_small, ui::color::text_dim);
  g_pw_ta = ui::textarea(col, room ? "Mot de passe du salon" : "Vide pour l’accès invité", true);
  lv_textarea_set_password_mode(g_pw_ta, true);
  lv_textarea_set_max_length(g_pw_ta, sizeof g_lreq.pw - 1);
  lv_textarea_set_text(g_pw_ta, g_lreq.pw);
  lv_obj_add_event_cb(g_pw_ta, on_login_submit, LV_EVENT_READY, nullptr);
  lv_obj_add_event_cb(g_pw_ta, [](lv_event_t*) { g_pw_ta = nullptr; }, LV_EVENT_DELETE, nullptr);
  const char* msg = nullptr;
  if (g_lreq.st == R_FAIL) msg = "Mot de passe refusé.";
  // MeshCore repeaters and rooms stay silent on a wrong password, so a timeout usually means that.
  else if (g_lreq.st == R_TIMEOUT) msg = "Pas de réponse : mot de passe refusé, ou nœud hors de portée.";
  else if (g_lreq.st == R_BAD) msg = "Envoi impossible pour l’instant.";
  if (msg) {
    lv_obj_t* m = label(col, msg, ui::font_small, ui::color::danger);
    lv_obj_set_width(m, lv_pct(100));
    lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP);
  }
  bool wait = g_lreq.st == R_WAIT;
  lv_obj_t* b = ui::button(col, wait ? "Connexion…" : "Se connecter", true, on_login_submit, nullptr);
  lv_obj_set_width(b, lv_pct(100));
  lv_obj_set_style_margin_top(b, 4, 0);
  if (wait) {
    lv_obj_add_state(b, LV_STATE_DISABLED);
    lv_obj_set_style_bg_color(b, ui::color::surface2, LV_STATE_DISABLED);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), ui::color::text_dim, 0);
    kfocus(b);
  } else {
    kfocus(g_pw_ta);
  }
}

// ---------------------------------------------------------------- telemetry
static void telemetry_cb(bool ok, const uint8_t* d, int len, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_mreq.token || g_mreq.st != R_WAIT) return;
  g_mreq.st = ok ? R_OK : R_TIMEOUT;
  g_mreq.n = ok ? parse_lpp(d, len, g_mreq.r, (int)(sizeof g_mreq.r / sizeof g_mreq.r[0])) : 0;
  refresh_if(V_TELEMETRY);
}
static void telemetry_start() {
  g_mreq.token++;
  memcpy(g_mreq.key, g_key, 32);
  g_mreq.st = R_WAIT;
  if (!mesh_api::request_telemetry(g_key, telemetry_cb, (void*)(uintptr_t)g_mreq.token)) g_mreq.st = R_FAIL;
}
static void on_telemetry_again(lv_event_t*) { telemetry_start(); go(V_TELEMETRY); }
static void on_telemetry_map(lv_event_t*) {
  for (int i = 0; i < g_mreq.n; i++) {
    if (g_mreq.r[i].type != LPP_GPS_TYPE) continue;
    char a[48];
    snprintf(a, sizeof a, "at:%.6f,%.6f", g_mreq.r[i].v[0], g_mreq.r[i].v[1]);
    ui::open("map", a);
    return;
  }
}

static void build_telemetry(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) { go(V_LIST); return; }
  if (g_mreq.st == R_IDLE || memcmp(g_mreq.key, g_key, 32)) telemetry_start();
  ui::header(root, c.name, "Mesures");
  lv_obj_t* col = body(root, 6);
  switch (g_mreq.st) {
    case R_WAIT: busy(col, "Demande des mesures…", "La réponse arrive en quelques secondes."); return;
    case R_FAIL:
      failure(col, "Demande impossible", "Trop de demandes en attente. Réessayez dans un instant.", "Réessayer",
              on_telemetry_again, nullptr, nullptr);
      return;
    case R_TIMEOUT:
      failure(col, "Pas de réponse",
              c.type == mesh_api::TYPE_REPEATER ? "Hors de portée, ou connectez-vous d’abord à ce répéteur."
                                                : "Hors de portée, ou ce nœud ne partage pas ses mesures avec vous.",
              "Réessayer", on_telemetry_again, nullptr, nullptr);
      return;
    default: break;
  }
  if (!g_mreq.n) {
    failure(col, "Aucune mesure", "La réponse ne contient aucune valeur lisible.", "Réessayer", on_telemetry_again,
            nullptr, nullptr);
    return;
  }
  lv_obj_t* card = info_card(col);
  bool gps = false;
  for (int i = 0; i < g_mreq.n; i++) {
    char l[40], val[40];
    format_reading(g_mreq.r[i], l, sizeof l, val, sizeof val);
    info_line(card, l, val, true);
    gps |= g_mreq.r[i].type == LPP_GPS_TYPE;
  }
  lv_obj_t* row = hstack(col, 6);
  lv_obj_set_width(row, lv_pct(100));
  if (gps) lv_obj_set_flex_grow(ui::button(row, "Voir sur la carte", false, on_telemetry_map, nullptr), 1);
  lv_obj_set_flex_grow(ui::button(row, "Actualiser", false, on_telemetry_again, nullptr), 1);
  kfocus(lv_group_get_obj_by_index(ui::group(), 0));
}

// ---------------------------------------------------------------- path
static void path_cb(bool ok, const uint8_t*, int, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_preq.token || g_preq.st != R_WAIT) return;
  g_preq.st = ok ? R_OK : R_TIMEOUT;
  if (ok) ui::toast("Chemin mis à jour", ui::Toast::Ok);
  refresh_if(V_PATH);
}
static void on_discover(lv_event_t*) {
  g_preq.token++;
  memcpy(g_preq.key, g_key, 32);
  g_preq.st = R_WAIT;
  if (!mesh_api::discover_path(g_key, path_cb, (void*)(uintptr_t)g_preq.token)) g_preq.st = R_FAIL;
  go(V_PATH);
}

static void build_path(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) { go(V_LIST); return; }
  if (memcmp(g_preq.key, g_key, 32)) g_preq.st = R_IDLE;
  ui::header(root, c.name, "Chemin");
  lv_obj_t* col = body(root, 6);
  if (g_preq.st == R_WAIT) {
    busy(col, "Recherche du chemin…", "Une demande part en diffusion : sa réponse révèle la route.");
    return;
  }
  uint8_t path[64];
  int hb = 1, hops = mesh_api::contact_path(g_key, path, sizeof path, hb);
  const char* note = g_preq.st == R_TIMEOUT ? "Pas de réponse à la recherche : nœud hors de portée."
                     : g_preq.st == R_FAIL ? "Recherche impossible pour l’instant."
                     : hops < 0 ? "Aucun chemin appris : les envois partent en diffusion."
                     : hops == 0 ? "À portée directe, aucun répéteur entre vous." : nullptr;
  if (note) {
    lv_obj_t* l = label(col, note, ui::font_small, g_preq.st == R_TIMEOUT || g_preq.st == R_FAIL ? ui::color::warn : ui::color::text_dim);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  }
  if (hops >= 0) {
    lv_obj_t* steps = vstack(col, 0);
    lv_obj_set_width(steps, lv_pct(100));
    trace_step(steps, "Moi", nullptr, false, 0, true, false);
    for (int i = 0; i < hops; i++) {
      char nm[56], hx[8];
      hop_name(path + i * hb, hb, nm, sizeof nm);
      to_hex(path + i * hb, hb, hx);
      trace_step(steps, nm, hx, false, 0, false, false);
    }
    trace_step(steps, c.name, nullptr, false, 0, true, true);
  }
  lv_obj_t* find = ui::button(col, "Découvrir le chemin", true, on_discover, nullptr);
  lv_obj_set_width(find, lv_pct(100));
  if (hops >= 0) {
    lv_obj_t* row = hstack(col, 6);
    lv_obj_set_width(row, lv_pct(100));
    if (hops > 0 || c.type == mesh_api::TYPE_REPEATER)
      lv_obj_set_flex_grow(ui::button(row, "Tracer la route", false, on_trace, nullptr), 1);
    lv_obj_set_flex_grow(ui::button(row, "Oublier", false, on_reset_path, nullptr), 1);
  }
  kfocus(find);
}

// ---------------------------------------------------------------- admin console
static constexpr int LOG_SIZE = 3000;
static char* g_log;               // PSRAM; oldest lines fall off
static uint8_t g_log_key[32];
static uint32_t g_cli_due;        // 0 = no command waiting for its reply
static lv_obj_t *g_log_lbl, *g_cli_ta;

static void log_show() {
  if (!g_log_lbl) return;
  lv_label_set_text(g_log_lbl, *g_log ? g_log : "Tapez une commande MeshCore, ou choisissez-en une.");
  lv_obj_t* box = lv_obj_get_parent(g_log_lbl);
  lv_obj_update_layout(box);
  lv_obj_scroll_to_y(box, LV_COORD_MAX, LV_ANIM_OFF);
}
static void log_add(const char* prefix, const char* text) {
  if (!g_log) return;
  char line[200];
  snprintf(line, sizeof line, "%s%s%s", *g_log ? "\n" : "", prefix, text);
  size_t have = strlen(g_log), add = strlen(line);
  if (have + add >= LOG_SIZE) {   // drop whole lines from the top
    const char* cut = strchr(g_log + (have + add - LOG_SIZE + 1), '\n');
    if (cut) memmove(g_log, cut + 1, strlen(cut + 1) + 1);
    else g_log[0] = 0;
  }
  strncat(g_log, line, LOG_SIZE - strlen(g_log) - 1);
  log_show();
}

static void cli_send(const char* cmd) {
  if (!*cmd) return;
  uint32_t timeout = 0;
  log_add("> ", cmd);
  if (!nodes_mesh::send_cli(g_key, cmd, timeout)) { log_add("", "Envoi impossible."); return; }
  g_cli_due = sys::millis() + timeout + 5000;
}
static void on_cli_enter(lv_event_t*) {
  char cmd[150];
  snprintf(cmd, sizeof cmd, "%s", lv_textarea_get_text(g_cli_ta));
  lv_textarea_set_text(g_cli_ta, "");
  cli_send(cmd);
}
static void on_quick(lv_event_t* e) {
  const char* cmd = (const char*)lv_event_get_user_data(e);
  if (!strcmp(cmd, "reboot"))
    ui::confirm("Redémarrer ce nœud ?", "Il sera injoignable le temps de redémarrer.", "Redémarrer",
                [](bool yes, void*) { if (yes && g_root && g_view == V_CONSOLE) cli_send("reboot"); }, nullptr, true);
  else cli_send(cmd);
}

static void build_console(lv_obj_t* root) {
  Contact c;
  if (!find_contact(g_key, c)) { go(V_LIST); return; }
  if (!g_log) g_log = (char*)calloc(1, LOG_SIZE);
  if (!g_log) { go(V_DETAIL); return; }
  if (memcmp(g_log_key, g_key, 32)) { g_log[0] = 0; g_cli_due = 0; memcpy(g_log_key, g_key, 32); }
  ui::header(root, c.name, "Console");
  lv_obj_t* out = ui::reader(root);
  g_log_lbl = label(out, "", ui::font_mono, ui::color::text);
  lv_obj_set_width(g_log_lbl, lv_pct(100));
  lv_label_set_long_mode(g_log_lbl, LV_LABEL_LONG_WRAP);
  lv_obj_add_event_cb(g_log_lbl, [](lv_event_t*) { g_log_lbl = nullptr; }, LV_EVENT_DELETE, nullptr);
  lv_obj_t* quick = hstack(root, 6);
  lv_obj_set_width(quick, lv_pct(100));
  lv_obj_set_style_pad_hor(quick, 6, 0);
  lv_obj_set_style_pad_ver(quick, 3, 0);
  lv_obj_add_flag(quick, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(quick, LV_DIR_HOR);
  lv_obj_set_scrollbar_mode(quick, LV_SCROLLBAR_MODE_OFF);
  static const char* const QUICK[] = {"advert", "clock sync", "neighbors", "ver", "get radio", "reboot"};
  for (const char* q : QUICK) {
    lv_obj_t* b = ui::button(quick, q, false, on_quick, (void*)q);
    lv_obj_set_height(b, 28);
    lv_obj_set_style_pad_hor(b, 8, 0);
  }
  lv_obj_t* bar = hstack(root, 0);
  lv_obj_set_width(bar, lv_pct(100));
  lv_obj_set_style_pad_hor(bar, 6, 0);
  lv_obj_set_style_pad_bottom(bar, 4, 0);
  g_cli_ta = ui::textarea(bar, "Commande, puis Entrée", true);
  lv_obj_set_width(g_cli_ta, lv_pct(100));
  lv_textarea_set_max_length(g_cli_ta, 140);
  lv_obj_add_event_cb(g_cli_ta, on_cli_enter, LV_EVENT_READY, nullptr);
  log_show();
  kfocus(g_cli_ta);
}

// ---------------------------------------------------------------- discovered, not stored
// Rows keep the key: a new advert can shift the ring while the screen is up.
static uint8_t g_found_keys[FOUND_MAX][32];
static void on_found_add(lv_event_t* e) {
  found_add((const uint8_t*)lv_event_get_user_data(e));
  go(found_count() ? V_FOUND : V_LIST);
}

static void build_found(lv_obj_t* root) {
  ui::header(root, "Découverts");
  lv_obj_t* col = body(root, 4);
  int n = found_count();
  if (!n) {
    ui::empty_state(col, LV_SYMBOL_OK, "Rien à ajouter", "Les nœuds entendus sans être ajoutés apparaîtront ici.");
    return;
  }
  lv_obj_t* first = nullptr;
  for (int i = n - 1; i >= 0; i--) {   // newest first
    const Contact& c = found_at(i);
    char detail[48];
    snprintf(detail, sizeof detail, "%s · %02x%02x %02x%02x", type_label(c.type), c.pub_key[0], c.pub_key[1], c.pub_key[2], c.pub_key[3]);
    memcpy(g_found_keys[i], c.pub_key, 32);
    lv_obj_t* r = ui::row(col, LV_SYMBOL_PLUS, c.name, detail, "Ajouter", on_found_add, g_found_keys[i]);
    if (!first) first = r;
  }
  kfocus(first);
}

// ---------------------------------------------------------------- dispatch
void build_view(View v, lv_obj_t* root) {
  g_pw_ta = nullptr;
  switch (v) {
    case V_DETAIL: build_detail(root); break;
    case V_ME: qr_screen(root, true); break;
    case V_QR: qr_screen(root, false); break;
    case V_STATUS: build_status(root); break;
    case V_TRACE: build_trace(root); break;
    case V_LOGIN: build_login(root); break;
    case V_TELEMETRY: build_telemetry(root); break;
    case V_PATH: build_path(root); break;
    case V_CONSOLE: build_console(root); break;
    case V_FOUND: build_found(root); break;
    default: break;
  }
}

void views_on_event(const mesh_api::Event& ev) {
  if (ev.type == mesh_api::EV_CLI_REPLY && ev.contact && ev.text && !memcmp(ev.contact->pub_key, g_log_key, 32)) {
    g_cli_due = 0;
    log_add("", ev.text);
  }
  if (ev.type == mesh_api::EV_RX_RAW && g_treq.st == R_WAIT &&
      parse_trace(ev.raw, ev.raw_len, g_treq.tag, ev.snr, g_treq.res)) {
    g_treq.st = R_OK;
    g_treq.rtt = sys::millis() - g_treq.sent;
    refresh_if(V_TRACE);
  }
}

void views_loop() {
  if (g_cli_due && (int32_t)(sys::millis() - g_cli_due) >= 0) {
    g_cli_due = 0;
    log_add("", "(pas de réponse)");
  }
  if (g_treq.st == R_WAIT && sys::millis() - g_treq.sent > g_treq.timeout) {
    g_treq.st = R_TIMEOUT;
    refresh_if(V_TRACE);
  }
}

void views_reset() {
  g_pw_ta = nullptr;
  if (g_sreq.st != R_WAIT) g_sreq.st = R_IDLE;   // a pending status reply is still ours (see on_status)
  g_treq.st = R_IDLE;
  if (g_lreq.st == R_WAIT) nodes_mesh::login_cancel();
  g_lreq.st = R_IDLE;
  if (g_mreq.st != R_WAIT) g_mreq.st = R_IDLE;
  g_preq.st = R_IDLE;
}

}  // namespace nodes
