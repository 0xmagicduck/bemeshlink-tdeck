// Réglages: one app, a stack of pages rebuilt in place (main list -> section -> detail).
#include "settings_ui.h"
#include "settings_logic.h"
#include "settings_mesh.h"
#include "ui/palette.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/gps.h"
#include "core/power.h"
#include "core/settings.h"
#include "core/sys.h"
#include <stdio.h>
#include <string.h>

namespace setui {

static lv_obj_t* g_root;
static Page g_entry = P_MAIN;   // "back" from here leaves the app
static Page g_page = P_MAIN, g_prev = P_MAIN, g_next = P_MAIN;
static uint32_t g_gen;
static lv_timer_t* g_timer;
static void (*g_tick)();
char g_arg[48];
bool g_arg_secure;

static const Page PARENT[] = {
  P_MAIN, P_MAIN, P_WIFI, P_WIFI, P_MAIN, P_RADIO, P_MAIN, P_NODE, P_MAIN, P_BT, P_MAIN, P_MAIN, P_MAIN, P_MAIN,
  P_MAIN, P_MAIN, P_MAIN, P_MAIN,
};
static void (*const BUILD[])() = {
  build_main, build_wifi, build_wifi_join, build_wifi_api, build_radio, build_radio_custom, build_node,
  build_node_name, build_bt, build_bt_pin, build_display, build_gps, build_storage, build_about, build_battery,
  build_sound, build_appearance, build_home,
};

Page page_now() { return g_page; }
Page page_before() { return g_prev; }
uint32_t generation() { return g_gen; }
void on_tick(void (*fn)()) { g_tick = fn; }

// ui::row leaves LV_OBJ_FLAG_SCROLL_ON_FOCUS off, so the trackball would move focus off screen.
void scroll_on_focus_all() {
  static lv_obj_t *first, *last;
  first = last = nullptr;
  lv_obj_tree_walk(g_root, [](lv_obj_t* o, void*) {
    if (lv_obj_get_group(o) != ui::group()) return LV_OBJ_TREE_WALK_NEXT;
    lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    if (!first) first = o;
    last = o;
    return LV_OBJ_TREE_WALK_NEXT;
  }, nullptr);
  // LV_OBJ_FLAG_USER_1 marks objects that already have the handler (the Wi-Fi list calls this again).
  if (first && !lv_obj_has_flag(first, LV_OBJ_FLAG_USER_1)) { scroll_top_on_focus(first); lv_obj_add_flag(first, LV_OBJ_FLAG_USER_1); }
  if (!last || last == first) return;
  // Every control on the last line (e.g. both stepper buttons) reveals what sits below it.
  lv_obj_t* line = lv_obj_get_parent(last);
  bool own_line = !lv_obj_has_flag(line, LV_OBJ_FLAG_SCROLLABLE);   // a stepper or button bar, not the column
  for (uint32_t i = 0; i < lv_obj_get_child_count(line); i++) {
    lv_obj_t* o = lv_obj_get_child(line, i);
    if (!own_line && o != last) continue;
    if (o == first || lv_obj_get_group(o) != ui::group() || lv_obj_has_flag(o, LV_OBJ_FLAG_USER_2)) continue;
    scroll_end_on_focus(o);
    lv_obj_add_flag(o, LV_OBJ_FLAG_USER_2);
  }
}

static void build_page() {
  BUILD[g_page]();
  lv_obj_tree_walk(g_root, [](lv_obj_t* o, void*) {
    if (lv_obj_check_type(o, &lv_textarea_class)) lv_obj_set_style_outline_width(o, 0, LV_STATE_FOCUS_KEY);
    return LV_OBJ_TREE_WALK_NEXT;
  }, nullptr);
  scroll_on_focus_all();
}

static void rebuild(void*) {
  if (!g_root) return;
  g_prev = g_page;
  g_page = g_next;
  g_gen++;
  g_tick = nullptr;
  lv_obj_clean(g_root);
  build_page();
}

void go(Page p) {
  g_next = p;
  lv_async_call_cancel(rebuild, nullptr);
  lv_async_call(rebuild, nullptr);
}

lv_obj_t* page(const char* title) {
  ui::header(g_root, title);
  return ui::column(g_root);
}

// ---------------- main list ----------------
static lv_obj_t *r_wifi, *r_bt, *r_gps;

static void wifi_summary(char* out, size_t n) {
  const char* ssid = net::ssid();
  if (!net::enabled()) { snprintf(out, n, "Désactivé"); return; }
  switch (net::state()) {
    case net::State::Online: snprintf(out, n, "Connecté à %s", ssid); break;
    case net::State::Connecting: snprintf(out, n, "Connexion à %s…", ssid); break;
    case net::State::Failed: snprintf(out, n, "Connexion à %s impossible", ssid); break;
    default: snprintf(out, n, ssid[0] ? "%s · hors ligne" : "Aucun réseau enregistré", ssid);
  }
}

static void bt_summary(char* out, size_t n) {
  char pin[12];
  setlogic::fmt_pin(pin, sizeof pin, sethw::ble_pin());
  if (!sethw::ble_enabled()) snprintf(out, n, "Désactivé");
  else if (mesh_api::self().ble_connected) snprintf(out, n, "Téléphone connecté");
  else snprintf(out, n, "Code %s", pin);
}

static void gps_summary(char* out, size_t n) {
  if (!gps::present()) snprintf(out, n, "Récepteur introuvable");
  else if (!gps::enabled()) snprintf(out, n, "Désactivé");
  else {
    gps::Fix f = gps::fix();
    if (f.valid) snprintf(out, n, "Position trouvée · %u satellites", f.sats);
    else snprintf(out, n, "Recherche de satellites…");
  }
}

static void main_tick() {
  char b[64];
  wifi_summary(b, sizeof b); row_detail(r_wifi, b);
  bt_summary(b, sizeof b); row_detail(r_bt, b);
  gps_summary(b, sizeof b); row_detail(r_gps, b);
}

static void reboot_cb(lv_event_t*) {
  ui::confirm("Redémarrer ?", "L’appareil sera de retour dans quelques secondes.", "Redémarrer",
              [](bool yes, void*) { if (yes) power::reboot(); }, nullptr);
}

static void shutdown_cb(lv_event_t*) {
  ui::confirm("Éteindre ?", "Vous ne recevrez plus de messages. Appuyez sur la boule pour rallumer.", "Éteindre",
              [](bool yes, void*) { if (yes) power::shutdown(); }, nullptr);
}

static void reset_cb(lv_event_t*) {
  ui::confirm("Tout effacer ?",
              "Contacts, canaux, messages, réglages et l’identité du nœud seront supprimés.", "Continuer",
              [](bool yes, void*) {
                if (!yes) return;
                ui::confirm("Dernière confirmation", "Impossible d’annuler. L’appareil redémarrera comme neuf.",
                            "Tout effacer", [](bool yes2, void*) {
                              if (yes2) settings::factory_reset();
                            }, nullptr, true);
              }, nullptr, true);
}

void build_main() {
  lv_obj_t* col = page("Réglages");
  char b[64], f[16], bw[16];

  ui::section(col, "Connexions");
  wifi_summary(b, sizeof b);
  r_wifi = nav_row(col, LV_SYMBOL_WIFI, "Wi-Fi", b, P_WIFI);
  bt_summary(b, sizeof b);
  r_bt = nav_row(col, LV_SYMBOL_BLUETOOTH, "Bluetooth", b, P_BT);
  mesh_api::RadioStats rs = mesh_api::radio();
  int p = setlogic::preset_match(rs.freq_mhz, rs.bw_khz, rs.sf, rs.cr);
  setlogic::fmt_decimal(f, sizeof f, rs.freq_mhz, 3);
  setlogic::fmt_decimal(bw, sizeof bw, rs.bw_khz, 2);
  snprintf(b, sizeof b, "%s · %s MHz · SF%u", p >= 0 ? setlogic::PRESETS[p].name : "Personnalisé", f, rs.sf);
  nav_row(col, LV_SYMBOL_AUDIO, "Radio LoRa", b, P_RADIO);

  ui::section(col, "Appareil");
  nav_row(col, ui::icon::CHIP, "Nœud", mesh_api::self().name, P_NODE);
  char t[16];
  setlogic::fmt_timeout(t, sizeof t, power::screen_timeout_s());
  snprintf(b, sizeof b, "Luminosité %u/16 · veille %s", power::brightness(), t);
  nav_row(col, LV_SYMBOL_EYE_OPEN, "Affichage", b, P_DISPLAY);
  sound_summary(b, sizeof b);
  nav_row(col, ui::icon::BELL, "Sons", b, P_SOUND);
  snprintf(b, sizeof b, "%s · %s", ui::palette::ACCENTS[ui::theme::accent()].name,
           ui::palette::CANVASES[ui::theme::canvas()].name);
  nav_row(col, LV_SYMBOL_TINT, "Apparence", b, P_APPEAR);
  nav_row(col, LV_SYMBOL_HOME, "Accueil", "Applications, ordre, colonne de droite", P_HOME);
  battery_summary(b, sizeof b);
  nav_row(col, LV_SYMBOL_BATTERY_3, "Batterie", b, P_BATTERY);
  gps_summary(b, sizeof b);
  r_gps = nav_row(col, LV_SYMBOL_GPS, "GPS", b, P_GPS);
  uint32_t used = 0, total = 0;
  if (sethw::fs_usage(used, total)) {
    char u[16], tt[16];
    setlogic::fmt_bytes(u, sizeof u, used);
    setlogic::fmt_bytes(tt, sizeof tt, total);
    snprintf(b, sizeof b, "%s utilisés sur %s", u, tt);
  } else {
    snprintf(b, sizeof b, "Mémoire indisponible");
  }
  nav_row(col, LV_SYMBOL_DRIVE, "Stockage", b, P_STORAGE);
  snprintf(b, sizeof b, "Version %s", sys::version());
  nav_row(col, LV_SYMBOL_LIST, "À propos", b, P_ABOUT);

  ui::section(col, "Système");
  row_icon_color(ui::row(col, ui::icon::QUESTION, "Assistant de démarrage", nullptr, nullptr,
                         [](lv_event_t*) { ui::open("welcome"); }, nullptr), ui::color::text_dim);
  row_icon_color(ui::row(col, LV_SYMBOL_REFRESH, "Redémarrer", nullptr, nullptr, reboot_cb, nullptr), ui::color::text_dim);
  row_icon_color(ui::row(col, LV_SYMBOL_POWER, "Éteindre", nullptr, nullptr, shutdown_cb, nullptr), ui::color::text_dim);
  lv_obj_t* r = ui::row(col, LV_SYMBOL_TRASH, "Réinitialisation d’usine", "Efface tout l’appareil", nullptr, reset_cb, nullptr);
  row_title_color(r, ui::color::danger);
  row_icon_color(r, ui::color::danger);

  // Coming back from a section: focus its row, not the top of the list.
  for (uint32_t i = 0; i < lv_obj_get_child_count(col); i++) {
    lv_obj_t* c = lv_obj_get_child(col, i);
    if (page_before() != P_MAIN && lv_obj_get_user_data(c) == (void*)(uintptr_t)page_before()) {
      focus_restore(c);
      break;
    }
  }
  on_tick(main_tick);
}

// ---------------- app ----------------
static void tick_cb(lv_timer_t*) { if (g_tick) g_tick(); }

static void create(lv_obj_t* root) {
  g_root = root;
  g_entry = !strcmp(ui::open_arg(), "wifi") ? P_WIFI : P_MAIN;
  g_page = g_next = g_entry;
  g_prev = P_MAIN;
  g_tick = nullptr;
  g_gen++;
  build_page();
  g_timer = lv_timer_create(tick_cb, 1000, nullptr);
}

static void destroy() {
  lv_async_call_cancel(rebuild, nullptr);
  if (g_timer) lv_timer_delete(g_timer);
  g_timer = nullptr;
  g_tick = nullptr;
  g_root = nullptr;
  g_gen++;   // pending HTTP callbacks see a stale generation and stay away from freed widgets
}

static bool on_back() {
  if (g_page == P_MAIN || g_page == g_entry) return false;
  go(PARENT[g_page]);
  return true;
}

static void boot() {
  sethw::ble_apply_saved();
}
}  // namespace setui

App app_settings = {"settings", "Réglages", LV_SYMBOL_SETTINGS, 0, setui::create, setui::destroy, setui::on_back,
                    setui::boot, nullptr, false};
