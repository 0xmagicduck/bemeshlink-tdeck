// Réglages > Wi-Fi: state, scan, join (password), forget, API server address.
#include "settings_ui.h"
#include "settings_logic.h"
#include "core/net.h"
#include "core/settings.h"
#include <stdio.h>
#include <string.h>
#include <string>

namespace setui {

// ---------------- Wi-Fi ----------------
static Status s_status;
static lv_obj_t* s_list;       // scan results container
static lv_obj_t* s_after[3];   // rows below the list: re-added to the group so focus follows the screen order
static bool s_scanning;
static net::State s_last_state;
static char s_last_ssid[33];

static void wifi_status_refresh() {
  char d[80];
  const char* ssid = net::ssid();
  if (!net::enabled()) {
    status_set(s_status, ui::color::text_faint, "Wi-Fi désactivé",
               "La carte, les nœuds et les mises à jour de bemeshlink.app en ont besoin.");
    return;
  }
  switch (net::state()) {
    case net::State::Online:
      snprintf(d, sizeof d, "Connecté · signal %s (%d dBm)", setlogic::wifi_quality(net::rssi()), net::rssi());
      status_set(s_status, ui::color::ok, ssid, d);
      break;
    case net::State::Connecting:
      status_set(s_status, ui::color::warn, ssid, "Connexion en cours…");
      break;
    case net::State::Failed:
      status_set(s_status, ui::color::danger, ssid, "Connexion impossible. Vérifiez le mot de passe ; nouvel essai chaque minute.");
      break;
    default:
      if (ssid[0]) status_set(s_status, ui::color::text_faint, ssid, "Hors ligne");
      else status_set(s_status, ui::color::text_faint, "Aucun réseau enregistré", "Choisissez un réseau ci-dessous.");
  }
}

static void join_cb(lv_event_t* e) {
  lv_obj_t* row = (lv_obj_t*)lv_event_get_current_target(e);
  net::Ap* ap = (net::Ap*)lv_obj_get_user_data(row);
  if (!ap) {   // "Autre réseau"
    g_arg[0] = 0;
    g_arg_secure = true;
    go(P_WIFI_JOIN);
    return;
  }
  snprintf(g_arg, sizeof g_arg, "%s", ap->ssid);
  g_arg_secure = ap->secure;
  bool current = !strcmp(ap->ssid, net::ssid());
  if (current && net::state() == net::State::Online) return;
  // A saved network that failed most likely has a new password: ask for it again.
  if (ap->secure && (!current || net::state() == net::State::Failed)) { go(P_WIFI_JOIN); return; }
  if (!ap->secure) net::connect(ap->ssid, "");
  else net::set_enabled(true);   // saved network: retry now
  char t[64];
  snprintf(t, sizeof t, "Connexion à %s…", ap->ssid);
  ui::toast(t);
}

static net::Ap s_aps[12];

static void fill_list(int n) {
  lv_obj_t* focused = lv_group_get_focused(ui::group());
  bool had_focus = focused && lv_obj_get_parent(focused) == s_list;
  lv_obj_clean(s_list);
  // Current network first, then by signal.
  for (int i = 0; i < n; i++)
    for (int j = i + 1; j < n; j++) {
      bool ci = !strcmp(s_aps[i].ssid, net::ssid()), cj = !strcmp(s_aps[j].ssid, net::ssid());
      if (cj > ci || (cj == ci && s_aps[j].rssi > s_aps[i].rssi)) { net::Ap t = s_aps[i]; s_aps[i] = s_aps[j]; s_aps[j] = t; }
    }
  if (n == 0) {
    lv_obj_t* r = ui::row(s_list, nullptr, "Aucun réseau à portée", "Rapprochez-vous d’une borne puis relancez la recherche.",
                          nullptr, nullptr, nullptr);
    row_title_color(r, ui::color::text_dim);
  }
  for (int i = 0; i < n; i++) {
    net::Ap& a = s_aps[i];
    bool current = !strcmp(a.ssid, net::ssid());
    const char* detail = current ? (net::state() == net::State::Online ? "Connecté" : "Enregistré") : nullptr;
    lv_obj_t* r = ui::row(s_list, nullptr, a.ssid, detail, nullptr, join_cb, &a);
    if (current && net::state() == net::State::Online) {
      lv_obj_t* mid = lv_obj_get_child(r, 1);   // [0] is the icon
      lv_obj_set_style_text_color(lv_obj_get_child(mid, 1), ui::color::ok, 0);
    }
    if (a.secure) lock_icon(r);
    signal_bars(r, setlogic::wifi_bars(a.rssi));
  }
  lv_obj_t* other = ui::row(s_list, LV_SYMBOL_PLUS, "Autre réseau…", nullptr, nullptr, join_cb, nullptr);
  row_icon_color(other, ui::color::text_dim);
  for (lv_obj_t* o : s_after)
    if (o) { lv_group_remove_obj(o); lv_group_add_obj(ui::group(), o); }
  scroll_on_focus_all();
  if (had_focus) lv_group_focus_obj(lv_obj_get_child(s_list, 0));
}

static void scan_row() {
  lv_obj_clean(s_list);
  lv_obj_t* r = lv_obj_create(s_list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), 34);
  lv_obj_set_style_pad_hor(r, 8, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 10, 0);
  lv_obj_t* sp = lv_spinner_create(r);
  lv_obj_set_size(sp, 16, 16);
  lv_obj_set_style_arc_width(sp, 2, 0);
  lv_obj_set_style_arc_width(sp, 2, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(sp, ui::color::surface2, 0);
  lv_obj_set_style_arc_color(sp, ui::color::accent, LV_PART_INDICATOR);
  label(r, "Recherche des réseaux…", ui::font_body, ui::color::text_dim);
}

static void start_scan() {
  net::scan_start();
  s_scanning = true;
  scan_row();
}

static void wifi_tick() {
  if (net::state() != s_last_state || strcmp(s_last_ssid, net::ssid())) {
    s_last_state = net::state();
    snprintf(s_last_ssid, sizeof s_last_ssid, "%s", net::ssid());
    wifi_status_refresh();
  } else if (net::state() == net::State::Online) {
    wifi_status_refresh();   // signal moves
  }
  if (s_scanning) {
    int n = net::scan_results(s_aps, 12);
    if (n >= 0) { s_scanning = false; fill_list(n); }
  }
}

static void wifi_toggle_cb(lv_event_t* e) {
  net::set_enabled(switch_on(e));
  go(P_WIFI);
}

static void rescan_cb(lv_event_t*) { if (!s_scanning) start_scan(); }

static void forget_cb(lv_event_t*) {
  char t[120];
  snprintf(t, sizeof t, "L’appareil ne se connectera plus à %s. Il faudra ressaisir le mot de passe.", net::ssid());
  ui::confirm("Oublier ce réseau ?", t, "Oublier", [](bool yes, void*) {
    if (!yes) return;
    net::connect("", "");   // shortcut: net has no forget(); an empty SSID clears the saved pair
    ui::toast("Réseau oublié", ui::Toast::Ok);
    go(P_WIFI);
  }, nullptr, true);
}

void build_wifi() {
  lv_obj_t* col = page("Wi-Fi");
  switch_row(col, "Wi-Fi", nullptr, net::enabled(), wifi_toggle_cb);
  s_after[0] = s_after[1] = s_after[2] = nullptr;
  s_list = nullptr;      // statics outlive the page: never reuse a list from a previous visit
  s_scanning = false;
  s_status = status(col);
  s_last_state = net::state();
  snprintf(s_last_ssid, sizeof s_last_ssid, "%s", net::ssid());
  wifi_status_refresh();
  if (net::enabled()) {
    ui::section(col, "Réseaux à proximité");
    s_list = lv_obj_create(col);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_size(s_list, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_list, 4, 0);
    lv_obj_remove_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
    start_scan();
    lv_obj_t* r = ui::row(col, LV_SYMBOL_REFRESH, "Relancer la recherche", nullptr, nullptr, rescan_cb, nullptr);
    row_icon_color(r, ui::color::text_dim);
    s_after[0] = r;
    if (net::ssid()[0]) {
      char b[64];
      snprintf(b, sizeof b, "Oublier %s", net::ssid());
      lv_obj_t* f = ui::row(col, LV_SYMBOL_TRASH, b, nullptr, nullptr, forget_cb, nullptr);
      row_icon_color(f, ui::color::danger);
      s_after[1] = f;
    }
  }
  ui::section(col, "Avancé");
  s_after[2] = nav_row(col, LV_SYMBOL_SETTINGS, "Serveur bemeshlink.app", net::api_base(), P_WIFI_API);
  on_tick(wifi_tick);
}

// ---------------- join ----------------
static lv_obj_t *j_ssid, *j_pass, *j_err;

static void join_submit(lv_event_t*) {
  const char* ssid = j_ssid ? lv_textarea_get_text(j_ssid) : g_arg;
  const char* pass = lv_textarea_get_text(j_pass);
  if (!*ssid) { msg(j_err, "Indiquez le nom du réseau.", ui::color::danger); ui::focus(j_ssid); return; }
  if (*pass && strlen(pass) < 8) { msg(j_err, "Un mot de passe Wi-Fi compte au moins 8 caractères.", ui::color::danger); ui::focus(j_pass); return; }
  net::connect(ssid, pass);
  char t[64];
  snprintf(t, sizeof t, "Connexion à %s…", ssid);
  ui::toast(t);
  go(P_WIFI);
}

static void show_cb(lv_event_t* e) { lv_textarea_set_password_mode(j_pass, !switch_on(e)); }

void build_wifi_join() {
  bool hidden = !g_arg[0];
  lv_obj_t* col = page(hidden ? "Autre réseau" : g_arg);
  lv_obj_set_style_pad_row(col, 6, 0);
  j_ssid = nullptr;
  if (hidden) {
    j_ssid = ui::textarea(col, "Nom du réseau (SSID)", true);
    lv_textarea_set_max_length(j_ssid, 32);
    lv_obj_add_event_cb(j_ssid, [](lv_event_t*) { ui::focus(j_pass); }, LV_EVENT_READY, nullptr);
  }
  j_pass = ui::textarea(col, hidden ? "Mot de passe (vide si ouvert)" : "Mot de passe", true);
  lv_textarea_set_password_mode(j_pass, true);
  lv_textarea_set_max_length(j_pass, 63);
  lv_obj_add_event_cb(j_pass, join_submit, LV_EVENT_READY, nullptr);
  switch_row(col, "Afficher le mot de passe", nullptr, false, show_cb);
  j_err = label(col, "", ui::font_small, ui::color::danger);
  lv_obj_set_width(j_err, lv_pct(100));
  lv_label_set_long_mode(j_err, LV_LABEL_LONG_WRAP);
  msg(j_err, "", ui::color::danger);
  lv_obj_t* bar = button_bar(col);
  lv_obj_t* b = ui::button(bar, "Se connecter", true, join_submit, nullptr);
  lv_obj_set_flex_grow(b, 1);
  ui::focus(hidden ? j_ssid : j_pass);
}

// ---------------- API server ----------------
static lv_obj_t* a_url;
static Status a_status;
static const char* const DEFAULT_BASE = "https://bemeshlink.app";

static bool find_int(const std::string& body, const char* key, long& out) {
  size_t p = body.find(key);
  if (p == std::string::npos) return false;
  p = body.find(':', p);
  if (p == std::string::npos) return false;
  out = strtol(body.c_str() + p + 1, nullptr, 10);
  return true;
}

static void health_done(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != generation()) return;   // page changed meanwhile
  char d[96];
  long age;
  // /healthz: 200 {"status":"ok",...} or 503 {"status":"stale",...} when the analysis is late (api.py).
  bool ok = r.status == 200 && r.body.find("\"ok\"") != std::string::npos;
  bool stale = r.status == 503 && r.body.find("\"stale\"") != std::string::npos;
  if (ok || stale) {
    if (find_int(r.body, "\"analysis_age_seconds\"", age) && age >= 0) {
      char a[24];
      setlogic::fmt_duration(a, sizeof a, (uint32_t)age);
      snprintf(d, sizeof d, "Dernière analyse il y a %s.", a);
    } else {
      snprintf(d, sizeof d, "Le serveur répond.");
    }
    status_set(a_status, ok ? ui::color::ok : ui::color::warn, ok ? "Serveur joignable" : "Analyse en retard", d);
  } else if (r.status <= 0) {
    status_set(a_status, ui::color::danger, "Serveur injoignable",
               net::state() == net::State::Online ? "Pas de réponse. Vérifiez l’adresse." : "Le Wi-Fi n’est pas connecté.");
  } else {
    snprintf(d, sizeof d, "Réponse inattendue (code %d). Est-ce bien un serveur bemeshlink ?", r.status);
    status_set(a_status, ui::color::warn, "Serveur inconnu", d);
  }
}

static void api_test(const char* base) {
  char url[96];
  snprintf(url, sizeof url, "%s/healthz", base);
  lv_obj_remove_flag(a_status.box, LV_OBJ_FLAG_HIDDEN);
  status_set(a_status, ui::color::text_faint, "Test en cours…", base);
  net::request("GET", url, "", nullptr, health_done, (void*)(uintptr_t)generation());
}

static void api_save(lv_event_t*) {
  char base[64];
  if (!setlogic::normalize_base_url(lv_textarea_get_text(a_url), base, sizeof base)) {
    lv_obj_remove_flag(a_status.box, LV_OBJ_FLAG_HIDDEN);
    status_set(a_status, ui::color::danger, "Adresse invalide", "Elle commence par https:// (ou http://) suivi du nom du serveur.");
    return;
  }
  lv_textarea_set_text(a_url, base);
  if (!strcmp(base, DEFAULT_BASE)) settings::erase("api_base");
  else settings::set_str("api_base", base);
  ui::toast("Adresse enregistrée", ui::Toast::Ok);
  api_test(base);
}

static void api_reset(lv_event_t*) {
  lv_textarea_set_text(a_url, DEFAULT_BASE);
  settings::erase("api_base");
  ui::toast("Adresse par défaut rétablie", ui::Toast::Ok);
  api_test(DEFAULT_BASE);
}

void build_wifi_api() {
  lv_obj_t* col = page("Serveur");
  lv_obj_set_style_pad_row(col, 6, 0);
  hint(col, "Adresse utilisée pour la carte, les nœuds et les mises à jour. Ne la changez que pour un serveur de test.");
  a_url = ui::textarea(col, DEFAULT_BASE, true);
  lv_textarea_set_max_length(a_url, 63);
  lv_textarea_set_text(a_url, net::api_base());
  lv_obj_add_event_cb(a_url, api_save, LV_EVENT_READY, nullptr);
  lv_obj_t* bar = button_bar(col);
  if (strcmp(net::api_base(), DEFAULT_BASE)) ui::button(bar, "Par défaut", false, api_reset, nullptr);
  ui::button(bar, "Tester", false, [](lv_event_t*) {
    char base[64];
    if (setlogic::normalize_base_url(lv_textarea_get_text(a_url), base, sizeof base)) api_test(base);
    else api_save(nullptr);   // shows the validation message
  }, nullptr);
  ui::button(bar, "Enregistrer", true, api_save, nullptr);
  a_status = status(col);
  lv_obj_add_flag(a_status.box, LV_OBJ_FLAG_HIDDEN);
  ui::focus(a_url);
}
}  // namespace setui
