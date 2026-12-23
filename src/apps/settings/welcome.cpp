// First-boot assistant: name, radio preset, position, Wi-Fi. Hidden app; opens itself once on a node
// that still carries its factory name, and again from Réglages > Assistant de démarrage.
#include "settings_logic.h"
#include "settings_mesh.h"
#include "settings_ui.h"
#include "core/gps.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/settings.h"
#include "ui/app.h"
#include <stdio.h>
#include <string.h>

namespace welcome {

using setui::hint;
static constexpr int STEPS = 4;   // then the closing page
static int g_step;                // kept while the Wi-Fi page is open
static bool g_resume;
static lv_obj_t *g_root, *g_ta;

static void build();
static void rebuild(void*) {
  if (!g_root) return;
  lv_group_remove_all_objs(ui::group());
  lv_obj_clean(g_root);
  build();
}
static void go(int step) {
  // Enter is still down: its release must not click whatever the next page focuses
  if (lv_indev_t* in = lv_indev_active()) lv_indev_wait_release(in);
  g_step = step;
  lv_async_call_cancel(rebuild, nullptr);
  lv_async_call(rebuild, nullptr);
}

static bool save_name() {
  if (!g_ta) return true;
  const char* t = lv_textarea_get_text(g_ta);
  setlogic::NameError e = setlogic::name_check(t);
  if (e != setlogic::NAME_OK) { ui::toast(setlogic::name_error_text(e), ui::Toast::Warn); return false; }
  if (strcmp(t, mesh_api::self().name)) mesh_api::set_name(t);
  return true;
}

static void next_cb(lv_event_t*) {
  if (g_step == 0 && !save_name()) return;
  if (g_step >= STEPS) { settings::set_int("onboarded", 1); ui::home(); return; }
  go(g_step + 1);
}
static void skip_cb(lv_event_t*) {
  settings::set_int("onboarded", 1);
  ui::home();
}

// Never focused: Enter walks through the assistant and must not overwrite a radio setting.
static void radio_step(lv_obj_t* col) {
  mesh_api::RadioStats r = mesh_api::radio();
  bool be = setlogic::preset_match(r.freq_mhz, r.bw_khz, r.sf, r.cr) == setlogic::PRESET_DEFAULT;
  char f[16], b[64];
  setlogic::fmt_decimal(f, sizeof f, r.freq_mhz, 3);
  snprintf(b, sizeof b, "%s MHz · SF%u", f, r.sf);
  setui::Status s = setui::status(col);
  setui::status_set(s, be ? ui::color::ok : ui::color::warn, be ? "Préréglage belge actif" : "Réglage différent du réseau belge", b);
  hint(col, "Tous les nœuds qui se parlent doivent utiliser le même réglage radio.");
  if (be) return;
  ui::row(col, LV_SYMBOL_REFRESH, "Utiliser le préréglage belge", nullptr, nullptr, [](lv_event_t*) {
      const setlogic::Preset& p = setlogic::PRESETS[setlogic::PRESET_DEFAULT];
      mesh_api::set_radio(p.freq, p.bw, p.sf, p.cr, mesh_api::radio().tx_power_dbm);
      go(1);
    }, nullptr);
}

static void position_step(lv_obj_t* col) {
  setui::switch_row(col, "GPS", "Pour la carte et le wardrive", gps::enabled(),
                    [](lv_event_t* e) { gps::set_enabled(setui::switch_on(e)); });
  setui::switch_row(col, "Partager ma position", "Visible sur la carte du réseau", sethw::share_location(),
                    [](lv_event_t* e) { sethw::set_share_location(setui::switch_on(e)); });
  ui::row(col, LV_SYMBOL_GPS, "Prendre la position GPS", "À ciel ouvert, après quelques minutes", nullptr,
          [](lv_event_t*) {
            gps::Fix f = gps::fix();
            if (!gps::enabled() || !f.valid) { ui::toast("Pas encore de position GPS.", ui::Toast::Warn); return; }
            mesh_api::set_position(f.lat, f.lon);
            ui::toast("Position enregistrée", ui::Toast::Ok);
          }, nullptr);
}

static lv_obj_t* wifi_step(lv_obj_t* col) {
  setui::Status s = setui::status(col);
  bool on = net::state() == net::State::Online;
  char b[64];
  snprintf(b, sizeof b, on ? "Connecté à %s" : "Pas encore connecté", net::ssid());
  setui::status_set(s, on ? ui::color::ok : ui::color::text_faint, b, "Le Wi-Fi apporte l’état du réseau, la carte et les mises à jour.");
  lv_obj_t* pick = ui::row_nav(col, LV_SYMBOL_WIFI, "Choisir un réseau", nullptr, nullptr, [](lv_event_t*) {
    g_resume = true;
    ui::open("settings", "wifi");
  }, nullptr);
  return on ? nullptr : pick;
}

static void done_step(lv_obj_t* col) {
  ui::section(col, "Sur l’accueil, au clavier");
  ui::kv_row(col, "Messages, Nœuds", "M, N");
  ui::kv_row(col, "Carte, Wardrive", "C, W");
  ui::kv_row(col, "Réseau, Réglages", "R, S");
  ui::kv_row(col, "Actions rapides", "Espace");
}

static void build() {
  static const char* const TITLES[STEPS + 1] = {"Bienvenue", "Radio", "Position", "Wi-Fi", "C’est prêt"};
  char n[8] = "";
  if (g_step < STEPS) snprintf(n, sizeof n, "%d/%d", g_step + 1, STEPS);
  ui::header(g_root, TITLES[g_step], n);
  lv_obj_t* col = ui::column(g_root);
  lv_obj_set_style_pad_row(col, ui::SP1 + 2, 0);
  g_ta = nullptr;
  lv_obj_t* own = nullptr;
  if (g_step == 0) {
    hint(col, "Choisissez le nom que les autres verront sur le réseau.");
    g_ta = ui::textarea(col, "Par exemple : Marie Ixelles", true);
    lv_textarea_set_max_length(g_ta, 40);
    mesh_api::SelfInfo me = mesh_api::self();
    if (!setlogic::is_default_name(me.name, me.pub_key)) lv_textarea_set_text(g_ta, me.name);
    lv_obj_add_event_cb(g_ta, next_cb, LV_EVENT_READY, nullptr);
  } else if (g_step == 1) radio_step(col);
  else if (g_step == 2) position_step(col);
  else if (g_step == 3) own = wifi_step(col);
  else done_step(col);

  lv_obj_t* bar = ui::action_bar(g_root, nullptr);
  if (g_step < STEPS) ui::button(bar, "Passer l’assistant", false, skip_cb, nullptr);
  lv_obj_t* next = ui::button(bar, g_step < STEPS ? "Suivant" : "Commencer", true, next_cb, nullptr);
  // Wi-Fi: picking a network comes first; otherwise Enter walks through the assistant
  if (g_step == 0) ui::focus(g_ta);
  else if (!own) ui::focus(next);
  else ui::focus(own);
}

static void create(lv_obj_t* root) {
  g_root = root;
  if (!g_resume) g_step = 0;
  g_resume = false;
  build();
}
static void destroy() {
  lv_async_call_cancel(rebuild, nullptr);
  g_root = g_ta = nullptr;
}
static bool on_back() {
  if (g_step > 0) { go(g_step - 1); return true; }
  settings::set_int("onboarded", 1);
  return false;
}

// Once per boot, when the main loop runs (the launcher exists by then).
static void bg_loop() {
  static bool checked;
  if (checked) return;
  checked = true;
  if (settings::get_int("onboarded", 0)) return;
  mesh_api::SelfInfo me = mesh_api::self();
  if (setlogic::is_default_name(me.name, me.pub_key)) ui::open("welcome");
  else settings::set_int("onboarded", 1);   // an existing node: never ask
}
}  // namespace welcome

App app_welcome = {"welcome", "Assistant", LV_SYMBOL_HOME, 0, welcome::create, welcome::destroy, welcome::on_back,
                   nullptr, welcome::bg_loop, true};
