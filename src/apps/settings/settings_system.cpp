// Réglages > Affichage, GPS, Stockage, À propos.
#include "settings_ui.h"
#include "settings_logic.h"
#include "settings_mesh.h"
#include "core/mesh_api.h"
#include "core/gps.h"
#include "core/net.h"
#include "core/power.h"
#include "core/battery.h"
#include "core/settings.h"
#include "core/sound.h"
#include "core/sys.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include "core/storage.h"

namespace setui {

// ---------------- Affichage ----------------
static lv_obj_t *d_bright, *d_slider, *d_timeout, *d_kbd;

static void bright_set(int v) {
  if (v < 1 || v > 16) return;
  power::set_brightness((uint8_t)v);
  lv_label_set_text_fmt(d_bright, "%d", v);
  stepper_limits(d_bright, v <= 1, v >= 16);
  lv_slider_set_value(d_slider, v, LV_ANIM_OFF);
}

static void timeout_step(int d) {
  int i = setlogic::timeout_index(power::screen_timeout_s()) + d;
  if (i < 0 || i >= setlogic::TIMEOUT_COUNT) return;
  power::set_screen_timeout_s(setlogic::TIMEOUTS[i]);
  char t[16];
  setlogic::fmt_timeout(t, sizeof t, setlogic::TIMEOUTS[i]);
  lv_label_set_text(d_timeout, t);
  stepper_limits(d_timeout, i == 0, i == setlogic::TIMEOUT_COUNT - 1);
}

static void kbd_step(int d) {
  int i = setlogic::kbd_index(power::keyboard_light()) + d;
  if (i < 0 || i >= setlogic::KBD_COUNT) return;
  power::set_keyboard_light(setlogic::KBD_LEVELS[i]);
  lv_label_set_text(d_kbd, setlogic::KBD_NAMES[i]);
  stepper_limits(d_kbd, i == 0, i == setlogic::KBD_COUNT - 1);
}

void build_display() {
  lv_obj_t* col = page("Affichage");
  char b[16];
  snprintf(b, sizeof b, "%u", power::brightness());
  d_bright = stepper(col, "Luminosité", b, [](lv_event_t*) { bright_set(power::brightness() - 1); },
                     [](lv_event_t*) { bright_set(power::brightness() + 1); });
  lv_obj_t* row = lv_obj_get_parent(d_bright);
  // The slider lives inside the stepper row for touch; the trackball uses - and +.
  lv_obj_set_height(row, 68);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_ver(row, 4, 0);
  lv_obj_set_style_pad_row(row, 0, 0);
  d_slider = lv_slider_create(row);
  lv_obj_set_size(d_slider, lv_pct(100), 6);
  lv_obj_set_style_margin_hor(d_slider, 4, 0);
  lv_obj_set_style_margin_top(d_slider, 8, 0);
  lv_obj_set_style_margin_bottom(d_slider, 6, 0);
  lv_slider_set_range(d_slider, 1, 16);
  lv_slider_set_value(d_slider, power::brightness(), LV_ANIM_OFF);
  lv_obj_set_style_bg_color(d_slider, ui::color::line, 0);
  lv_obj_set_style_bg_opa(d_slider, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(d_slider, ui::color::accent, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(d_slider, ui::color::text, LV_PART_KNOB);
  lv_obj_set_style_pad_all(d_slider, 3, LV_PART_KNOB);
  lv_obj_set_ext_click_area(d_slider, 6);   // stays clear of the - and + buttons above
  lv_group_remove_obj(d_slider);
  lv_obj_add_event_cb(d_slider, [](lv_event_t* e) {
    bright_set(lv_slider_get_value((lv_obj_t*)lv_event_get_target(e)));
  }, LV_EVENT_VALUE_CHANGED, nullptr);

  stepper_limits(d_bright, power::brightness() <= 1, power::brightness() >= 16);
  if (uint8_t cap = power::brightness_cap(); cap < 16)   // why the slider may seem to do nothing
    hint(col, cap == 3 ? "Écran de nuit actif : 3/16 au plus pour le moment."
                       : "Mode économie : 4/16 au plus pour le moment.");
  setlogic::fmt_timeout(b, sizeof b, power::screen_timeout_s());
  d_timeout = stepper(col, "Veille de l’écran", b, [](lv_event_t*) { timeout_step(-1); },
                      [](lv_event_t*) { timeout_step(1); });
  int ti = setlogic::timeout_index(power::screen_timeout_s());
  stepper_limits(d_timeout, ti == 0, ti == setlogic::TIMEOUT_COUNT - 1);
  int k = setlogic::kbd_index(power::keyboard_light());
  d_kbd = stepper(col, "Clavier éclairé", setlogic::KBD_NAMES[k], [](lv_event_t*) { kbd_step(-1); },
                  [](lv_event_t*) { kbd_step(1); });
  stepper_limits(d_kbd, k == 0, k == setlogic::KBD_COUNT - 1);
  char night[64];
  snprintf(night, sizeof night, "De %02d:%02d à %02d:%02d (horaires dans Sons)", sound::night_from() / 60,
           sound::night_from() % 60, sound::night_to() / 60, sound::night_to() % 60);
  switch_row(col, "Écran tamisé la nuit", night, power::night_dim(),
             [](lv_event_t* e) { power::set_night_dim(switch_on(e)); });
  hint(col, "Écran éteint, le nœud continue de recevoir. Une touche ou la boule le rallume.");
}

// ---------------- GPS ----------------
static Status g_status;
static lv_obj_t *g_rows, *g_lat, *g_alt, *g_sats;

static void gps_refresh() {
  char d[96];
  if (!gps::present()) {
    status_set(g_status, ui::color::danger, "Récepteur introuvable", "Le module GPS ne répond pas. Redémarrez l’appareil.");
  } else if (!gps::enabled()) {
    status_set(g_status, ui::color::text_faint, "GPS désactivé", "Économise la batterie. La carte et le wardrive en ont besoin.");
  } else {
    gps::Fix f = gps::fix();
    if (!f.valid) status_set(g_status, ui::color::warn, "Recherche de satellites…", "Placez-vous à ciel ouvert ; la première position peut prendre quelques minutes.");
    else {
      snprintf(d, sizeof d, "Précision %s.", setlogic::hdop_quality(f.hdop));
      status_set(g_status, ui::color::ok, "Position trouvée", d);
    }
  }
  if (!g_rows) return;
  gps::Fix f = gps::fix();
  if (f.valid) {
    setlogic::fmt_latlon(d, sizeof d, f.lat, f.lon);
    row_value(g_lat, d, ui::color::text_dim);
    snprintf(d, sizeof d, "%.0f m", f.alt_m);
    row_value(g_alt, d, ui::color::text_dim);
    snprintf(d, sizeof d, "%u", f.sats);
    row_value(g_sats, d, ui::color::text_dim);
  }
  if (f.valid) lv_obj_remove_flag(g_rows, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(g_rows, LV_OBJ_FLAG_HIDDEN);
}

void build_gps() {
  lv_obj_t* col = page("GPS");
  switch_row(col, "GPS", nullptr, gps::enabled(), [](lv_event_t* e) {
    gps::set_enabled(switch_on(e));
    go(P_GPS);
  });
  g_status = status(col);
  g_rows = nullptr;
  if (gps::enabled() && gps::present()) {
    g_rows = lv_obj_create(col);
    lv_obj_remove_style_all(g_rows);
    lv_obj_set_size(g_rows, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(g_rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(g_rows, 4, 0);
    lv_obj_remove_flag(g_rows, LV_OBJ_FLAG_SCROLLABLE);
    g_lat = ui::row(g_rows, nullptr, "Position", nullptr, nullptr, nullptr, nullptr);
    g_alt = ui::row(g_rows, nullptr, "Altitude", nullptr, nullptr, nullptr, nullptr);
    g_sats = ui::row(g_rows, nullptr, "Satellites", nullptr, nullptr, nullptr, nullptr);
    ui::row(g_rows, LV_SYMBOL_HOME, "Utiliser pour mon nœud", "Position envoyée dans vos annonces", nullptr,
            [](lv_event_t*) {
              gps::Fix f = gps::fix();
              if (!f.valid) return;
              mesh_api::set_position(f.lat, f.lon);
              ui::toast("Position du nœud mise à jour", ui::Toast::Ok);
            }, nullptr);
  }
  gps_refresh();
  on_tick(gps_refresh);
}

// ---------------- Stockage ----------------
static lv_obj_t* usage_card(lv_obj_t* col, const char* caption, uint64_t used, uint64_t total, const char* what) {
  lv_obj_t* c = ui::card(col);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(c, 10, 0);
  lv_obj_set_style_pad_row(c, 4, 0);
  label(c, caption, ui::font_small, ui::color::text_dim);
  lv_obj_t* line = lv_obj_create(c);
  lv_obj_remove_style_all(line);
  lv_obj_set_size(line, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(line, 6, 0);
  char u[16], t[32];
  setlogic::fmt_bytes(u, sizeof u, used);
  label(line, u, ui::font_title, ui::color::text);
  char tt[16];
  setlogic::fmt_bytes(tt, sizeof tt, total);
  snprintf(t, sizeof t, "sur %s", tt);
  lv_obj_t* of = label(line, t, ui::font_small, ui::color::text_dim);
  lv_obj_set_style_pad_bottom(of, 2, 0);
  lv_obj_t* bar = lv_bar_create(c);
  lv_obj_set_size(bar, lv_pct(100), 6);
  lv_bar_set_range(bar, 0, 1000);
  lv_bar_set_value(bar, total ? (int32_t)((uint64_t)used * 1000 / total) : 0, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(bar, ui::color::line, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, used * 10ULL > total * 9ULL ? ui::color::danger : ui::color::accent, LV_PART_INDICATOR);
  if (what) label(c, what, ui::font_small, ui::color::text_faint);
  return c;
}

void build_storage() {
  lv_obj_t* col = page("Stockage");
  uint32_t used, total;
  if (sethw::fs_usage(used, total)) {
    usage_card(col, "Mémoire interne", used, total, "Contacts, canaux, messages et réglages");
    ui::section(col, "Plus gros fichiers");
    sethw::FileInfo files[8];
    int n = sethw::fs_files(files, 8);
    for (int i = 0; i < n; i++) {
      char s[16];
      setlogic::fmt_bytes(s, sizeof s, files[i].size);
      ui::row(col, nullptr, setlogic::file_label(files[i].name), nullptr, s, nullptr, nullptr);
    }
    if (n == 0) hint(col, "Aucun fichier pour l’instant.");
  } else {
    ui::empty_state(col, LV_SYMBOL_WARNING, "Mémoire illisible", "Le système de fichiers ne répond pas. Redémarrez l’appareil.");
  }
  ui::section(col, "Carte SD");
  if (storage::begin()) usage_card(col, "Carte SD", storage::used_bytes(), storage::total_bytes(), "Cartes hors ligne et traces");
  else hint(col, "Aucune carte détectée. Insérez une carte FAT32 : la carte hors ligne s’y enregistre.");
}

// ---------------- À propos ----------------
static lv_obj_t *a_qr, *a_qr_caption, *a_toggle, *a_up, *a_heap, *a_psram, *a_server;
static bool a_show_site;

static void about_qr() {
  mesh_api::SelfInfo me = mesh_api::self();
  char data[220], hx[65];
  if (a_show_site) {
    setlogic::hex(hx, me.pub_key, 32);
    snprintf(data, sizeof data, "%s/#node=%s", net::api_base(), hx);
  } else {
    setlogic::contact_uri(data, sizeof data, me.name, me.pub_key);
  }
  lv_qrcode_update(a_qr, data, strlen(data));
  lv_label_set_text(a_qr_caption, a_show_site ? "Scannez pour ouvrir votre nœud sur bemeshlink.app."
                                              : "Scannez avec l’app MeshCore pour m’ajouter en contact.");
  lv_obj_t* mid = lv_obj_get_child(a_toggle, 1);
  if (mid) lv_label_set_text(lv_obj_get_child(mid, 0), a_show_site ? "Afficher mon contact MeshCore" : "Ma page sur bemeshlink.app");
}

static void about_tick() {
  char b[24];
  setlogic::fmt_duration(b, sizeof b, sethw::uptime_s());
  row_value(a_up, b, ui::color::text_dim);
  setlogic::fmt_bytes(b, sizeof b, sys::free_heap());
  row_value(a_heap, b, ui::color::text_dim);
  setlogic::fmt_bytes(b, sizeof b, sys::free_psram());
  row_value(a_psram, b, ui::color::text_dim);
}

static void server_done(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != generation()) return;
  bool ok = r.status == 200 && r.body.find("\"ok\"") != std::string::npos;
  bool stale = r.status == 503 && r.body.find("\"stale\"") != std::string::npos;   // analysis late (api.py)
  row_value(a_server, ok ? "En ligne" : stale ? "Analyse en retard" : r.status <= 0 ? "Injoignable" : "Erreur",
            ok ? ui::color::ok : ui::color::warn);
}

void build_about() {
  lv_obj_t* col = page("À propos");
  mesh_api::SelfInfo me = mesh_api::self();

  // Identity card: QR on the left, name and key on the right.
  lv_obj_t* c = ui::card(col);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_all(c, 8, 0);
  lv_obj_set_style_pad_column(c, 10, 0);
  lv_obj_t* qbox = lv_obj_create(c);   // white quiet zone, scanners need it
  lv_obj_remove_style_all(qbox);
  lv_obj_set_size(qbox, 108, 108);
  lv_obj_set_style_bg_opa(qbox, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(qbox, ui::color::paper, 0);
  lv_obj_set_style_radius(qbox, 6, 0);
  a_qr = lv_qrcode_create(qbox);
  lv_qrcode_set_size(a_qr, 100);   // 2 px per module up to QR version 8 (the contact URI)
  lv_qrcode_set_dark_color(a_qr, lv_color_black());
  lv_qrcode_set_light_color(a_qr, ui::color::paper);
  lv_obj_center(a_qr);
  lv_obj_t* right = lv_obj_create(c);
  lv_obj_remove_style_all(right);
  lv_obj_set_flex_grow(right, 1);
  lv_obj_set_height(right, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(right, 3, 0);
  lv_obj_t* nm = label(right, me.name, ui::font_body, ui::color::text);
  lv_obj_set_width(nm, lv_pct(100));
  lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
  char hx[65];
  setlogic::hex(hx, me.pub_key, 32);
  lv_obj_t* k = label(right, hx, ui::font_mono, ui::color::text_dim);
  lv_obj_set_width(k, lv_pct(100));
  lv_label_set_long_mode(k, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(k, 2, 0);
  a_qr_caption = label(right, "", ui::font_small, ui::color::text_faint);
  lv_obj_set_width(a_qr_caption, lv_pct(100));
  lv_label_set_long_mode(a_qr_caption, LV_LABEL_LONG_WRAP);

  a_toggle = ui::row(col, LV_SYMBOL_SHUFFLE, "", nullptr, nullptr, [](lv_event_t*) {
    a_show_site = !a_show_site;
    about_qr();
  }, nullptr);
  about_qr();

  ui::section(col, "Logiciel");
  char b[48];
  snprintf(b, sizeof b, "%s · %s", sys::version(), sys::git_rev());
  ui::row(col, nullptr, "BeMeshLink", nullptr, b, nullptr, nullptr);
  ui::row(col, nullptr, "MeshCore", nullptr, sethw::meshcore_version(), nullptr, nullptr);
  a_server = ui::row(col, nullptr, "bemeshlink.app", nullptr, net::state() == net::State::Online ? "Vérification…" : "Hors ligne",
                     nullptr, nullptr);
  if (net::state() == net::State::Online) {
    char url[96];
    snprintf(url, sizeof url, "%s/healthz", net::api_base());
    net::request("GET", url, "", nullptr, server_done, (void*)(uintptr_t)generation());
  }

  ui::section(col, "Appareil");
  a_up = ui::row(col, nullptr, "Allumé depuis", nullptr, " ", nullptr, nullptr);
  char tot[16];
  setlogic::fmt_bytes(tot, sizeof tot, sethw::heap_total());
  snprintf(b, sizeof b, "Mémoire libre (sur %s)", tot);
  a_heap = ui::row(col, nullptr, b, nullptr, " ", nullptr, nullptr);
  setlogic::fmt_bytes(tot, sizeof tot, sethw::psram_total());
  snprintf(b, sizeof b, "PSRAM libre (sur %s)", tot);
  a_psram = ui::row(col, nullptr, b, nullptr, " ", nullptr, nullptr);
  about_tick();
  on_tick(about_tick);
}
}  // namespace setui

namespace setui {
// ---------------- battery ----------------
void battery_summary(char* out, size_t n) {
  char t[24];
  battery::fmt_minutes(t, sizeof t, power::minutes_left());
  uint8_t pct = power::battery_percent();
  if (power::charging()) {
    if (pct >= 100) snprintf(out, n, "En charge · pleine");
    else if (t[0]) snprintf(out, n, "En charge · %u %% · pleine dans %s", pct, t);
    else snprintf(out, n, "En charge · %u %%", pct);
  } else if (t[0]) {
    snprintf(out, n, "%u %% · %s restantes%s", pct, t, power::eco() ? " · économie" : "");
  } else {
    snprintf(out, n, "%u %%%s", pct, power::eco() ? " · économie" : "");
  }
}

static Status b_status;

static void battery_tick() {
  char s[64], d[96];
  battery_summary(s, sizeof s);
  if (power::charging()) snprintf(d, sizeof d, "L’estimation se précise pendant la charge.");
  else if (power::minutes_left() < 0) snprintf(d, sizeof d, "Estimation après une vingtaine de minutes d’utilisation sur batterie.");
  else snprintf(d, sizeof d, "D’après votre consommation des dernières heures.");
  lv_color_t c = power::charging() ? ui::color::ok : power::battery_percent() <= 10 ? ui::color::danger
                 : power::eco() ? ui::color::warn : ui::color::ok;
  status_set(b_status, c, s, d);
}

void build_battery() {
  lv_obj_t* col = page("Batterie");
  b_status = status(col);
  battery_tick();
  ui::section(col, "Économie d’énergie");
  char d[96];
  snprintf(d, sizeof d, "Sous %u %% sur batterie : écran plus sombre, veille en 30 s, clavier éteint", power::eco_threshold());
  switch_row(col, "Économie automatique", d, power::eco_auto(), [](lv_event_t* e) { power::set_eco_auto(switch_on(e)); });
  switch_row(col, "Économie maintenant", "Les mêmes réglages, quel que soit le niveau", power::eco_forced(),
             [](lv_event_t* e) { power::set_eco_forced(switch_on(e)); });
  hint(col, "En économie, les vérifications de mises à jour et du réseau en arrière-plan attendent que vous ouvriez l’app. "
            "Sous 2 %, l’appareil s’éteint proprement pour protéger vos messages.");
  on_tick(battery_tick);
}
}  // namespace setui
