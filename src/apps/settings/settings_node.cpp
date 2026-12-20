// Réglages > Nœud (name, position, contacts) and Bluetooth (MeshCore phone app, PIN).
#include "settings_ui.h"
#include "settings_logic.h"
#include "settings_mesh.h"
#include "core/mesh_api.h"
#include "core/gps.h"
#include "core/power.h"
#include <stdio.h>
#include <string.h>

namespace setui {

// ---------------- Nœud ----------------
static lv_obj_t* n_pos;

static void pos_text(char* out, size_t n) {
  mesh_api::SelfInfo me = mesh_api::self();
  if (me.lat == 0 && me.lon == 0) { snprintf(out, n, "Aucune position enregistrée"); return; }
  setlogic::fmt_latlon(out, n, me.lat, me.lon);
}

static void from_gps_cb(lv_event_t*) {
  if (!gps::enabled()) { ui::toast("Activez d’abord le GPS.", ui::Toast::Warn); return; }
  gps::Fix f = gps::fix();
  if (!f.valid) { ui::toast("Pas encore de position GPS. Réessayez à ciel ouvert.", ui::Toast::Warn); return; }
  mesh_api::set_position(f.lat, f.lon);
  char b[48];
  pos_text(b, sizeof b);
  if (n_pos) row_detail(n_pos, b);
  ui::toast("Position mise à jour", ui::Toast::Ok);
}

void build_node() {
  lv_obj_t* col = page("Nœud");
  mesh_api::SelfInfo me = mesh_api::self();
  nav_row(col, nullptr, "Nom", me.name, P_NODE_NAME);

  ui::section(col, "Position");
  char b[48];
  pos_text(b, sizeof b);
  n_pos = ui::row(col, LV_SYMBOL_GPS, "Prendre la position GPS", b, nullptr, from_gps_cb, nullptr);
  bool share = sethw::share_location();
  switch_row(col, "Partager dans mes annonces", share ? "Visible sur la carte du réseau" : "Votre position reste privée", share,
             [](lv_event_t* e) {
               bool on = switch_on(e);
               sethw::set_share_location(on);
               row_detail(lv_obj_get_parent((lv_obj_t*)lv_event_get_target(e)),
                          on ? "Visible sur la carte du réseau" : "Votre position reste privée");
             });

  ui::section(col, "Contacts");
  bool aa = sethw::auto_add();
  switch_row(col, "Ajouter les nœuds entendus", aa ? "Chaque annonce reçue crée un contact" : "Vous ajoutez vos contacts vous-même", aa,
             [](lv_event_t* e) {
               bool on = switch_on(e);
               sethw::set_auto_add(on);
               row_detail(lv_obj_get_parent((lv_obj_t*)lv_event_get_target(e)),
                          on ? "Chaque annonce reçue crée un contact" : "Vous ajoutez vos contacts vous-même");
             });
  ui::row(col, LV_SYMBOL_UPLOAD, "Envoyer une annonce", "Faites-vous connaître de tout le réseau", nullptr,
          [](lv_event_t*) {
            mesh_api::send_advert(true);
            ui::toast("Annonce envoyée", ui::Toast::Ok);
          }, nullptr);

  ui::section(col, "Messages privés");
  bool ma = sethw::multi_acks();
  switch_row(col, "Accusés multiples", ma ? "Vos accusés partent deux fois : plus sûr, un peu plus de trafic"
                                          : "Un seul accusé par message reçu", ma,
             [](lv_event_t* e) {
               bool on = switch_on(e);
               sethw::set_multi_acks(on);
               row_detail(lv_obj_get_parent((lv_obj_t*)lv_event_get_target(e)),
                          on ? "Vos accusés partent deux fois : plus sûr, un peu plus de trafic"
                             : "Un seul accusé par message reçu");
             });
}

// ---------------- name ----------------
static lv_obj_t *nn_ta, *nn_count, *nn_err;

static void name_changed() {
  const char* t = lv_textarea_get_text(nn_ta);
  int len = (int)strlen(t);
  lv_label_set_text_fmt(nn_count, "%d/%d", len, setlogic::NAME_BYTES);
  lv_obj_set_style_text_color(nn_count, len > setlogic::NAME_BYTES ? ui::color::danger : ui::color::text_faint, 0);
  setlogic::NameError e = setlogic::name_check(t);
  lv_label_set_text(nn_err, e == setlogic::NAME_OK || e == setlogic::NAME_EMPTY ? "" : setlogic::name_error_text(e));
}

static void name_save(lv_event_t*) {
  const char* t = lv_textarea_get_text(nn_ta);
  setlogic::NameError e = setlogic::name_check(t);
  if (e != setlogic::NAME_OK) { lv_label_set_text(nn_err, setlogic::name_error_text(e)); return; }
  mesh_api::set_name(t);
  ui::toast("Nom enregistré. Il circulera avec votre prochaine annonce.", ui::Toast::Ok);
  go(P_NODE);
}

void build_node_name() {
  lv_obj_t* col = page("Nom du nœud");
  lv_obj_set_style_pad_row(col, 6, 0);
  nn_ta = ui::textarea(col, "Par exemple : Marie Ixelles", true);
  lv_textarea_set_max_length(nn_ta, 40);   // bytes are checked by name_check
  lv_textarea_set_text(nn_ta, mesh_api::self().name);
  lv_obj_add_event_cb(nn_ta, [](lv_event_t*) { name_changed(); }, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(nn_ta, name_save, LV_EVENT_READY, nullptr);

  lv_obj_t* line = lv_obj_create(col);
  lv_obj_remove_style_all(line);
  lv_obj_set_size(line, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(line, 4, 0);
  nn_err = label(line, "", ui::font_small, ui::color::danger);
  lv_obj_set_width(nn_err, lv_pct(80));
  lv_label_set_long_mode(nn_err, LV_LABEL_LONG_WRAP);
  nn_count = label(line, "", ui::font_small, ui::color::text_faint);
  lv_obj_align(nn_count, LV_ALIGN_TOP_RIGHT, 0, 0);

  hint(col, "Visible par tout le réseau MeshCore et sur bemeshlink.app.");
  lv_obj_t* bar = button_bar(col);
  lv_obj_t* b = ui::button(bar, "Enregistrer", true, name_save, nullptr);
  lv_obj_set_flex_grow(b, 1);
  name_changed();
  ui::focus(nn_ta);
}

// ---------------- Bluetooth ----------------
static lv_obj_t *b_dot, *b_state, *b_help;

static void bt_refresh() {
  if (!b_dot) return;
  bool on = mesh_api::self().ble_connected;
  lv_obj_set_style_bg_color(b_dot, on ? ui::color::ok : ui::color::text_faint, 0);
  lv_label_set_text(b_state, on ? "Téléphone connecté" : "En attente d’un téléphone");
  char n[48], d[120];
  sethw::ble_name(n, sizeof n);
  if (on) snprintf(d, sizeof d, "L’app MeshCore utilise ce nœud sous le nom %s.", n);
  else snprintf(d, sizeof d, "Dans l’app MeshCore, ajoutez l’appareil %s puis saisissez ce code.", n);
  lv_label_set_text(b_help, d);
}

void build_bt() {
  lv_obj_t* col = page("Bluetooth");
  switch_row(col, "Bluetooth", nullptr, sethw::ble_enabled(), [](lv_event_t* e) {
    sethw::ble_set_enabled(switch_on(e));
    go(P_BT);
  });
  b_dot = nullptr;
  if (sethw::ble_enabled()) {
    // The PIN is what the user came for: the biggest thing on the page, connection state under it.
    lv_obj_t* c = ui::card(col);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(c, 10, 0);
    lv_obj_set_style_pad_row(c, 2, 0);
    label(c, "Code d’appairage", ui::font_small, ui::color::text_dim);
    char pin[12];
    setlogic::fmt_pin(pin, sizeof pin, sethw::ble_pin());
    lv_obj_t* p = label(c, pin, ui::font_display, ui::color::text);
    lv_obj_set_style_text_letter_space(p, 2, 0);
    if (sethw::ble_pin_saved() != sethw::ble_pin()) {
      char d[64], np[12];
      setlogic::fmt_pin(np, sizeof np, sethw::ble_pin_saved());
      snprintf(d, sizeof d, "Devient %s au prochain démarrage", np);
      label(c, d, ui::font_small, ui::color::warn);
    }
    lv_obj_t* line = lv_obj_create(c);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_top(line, 6, 0);
    lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line, 8, 0);
    b_dot = lv_obj_create(line);
    lv_obj_remove_style_all(b_dot);
    lv_obj_set_size(b_dot, 8, 8);
    lv_obj_set_style_radius(b_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b_dot, LV_OPA_COVER, 0);
    b_state = label(line, "", ui::font_body, ui::color::text);
    b_help = label(c, "", ui::font_small, ui::color::text_dim);
    lv_obj_set_width(b_help, lv_pct(100));
    lv_label_set_long_mode(b_help, LV_LABEL_LONG_WRAP);
    bt_refresh();
  } else {
    hint(col, "L’app MeshCore du téléphone ne peut plus se connecter. Le nœud continue de fonctionner seul.");
  }
  nav_row(col, LV_SYMBOL_EDIT, "Changer le code", nullptr, P_BT_PIN);
  on_tick(bt_refresh);
}

// ---------------- PIN ----------------
static lv_obj_t *p_ta, *p_err;

static void pin_save(lv_event_t*) {
  uint32_t pin;
  if (!setlogic::parse_pin(lv_textarea_get_text(p_ta), pin)) {
    msg(p_err, "Six chiffres, sans commencer par 0.", ui::color::danger);
    return;
  }
  sethw::ble_set_pin(pin);
  ui::confirm("Redémarrer maintenant ?", "Le nouveau code sera actif après le redémarrage. Il faudra ré-appairer le téléphone.",
              "Redémarrer", [](bool yes, void*) {
                if (yes) power::reboot();
                else { ui::toast("Code enregistré pour le prochain démarrage", ui::Toast::Ok); go(P_BT); }
              }, nullptr);
}

void build_bt_pin() {
  lv_obj_t* col = page("Code d’appairage");
  lv_obj_set_style_pad_row(col, 6, 0);
  p_ta = ui::textarea(col, "6 chiffres", true);
  lv_textarea_set_placeholder_text(p_ta, "Nouveau code à 6 chiffres");
  lv_textarea_set_accepted_chars(p_ta, "0123456789");
  lv_textarea_set_max_length(p_ta, 6);
  lv_obj_set_style_text_font(p_ta, ui::font_title, 0);
  lv_obj_set_style_text_letter_space(p_ta, 4, 0);
  lv_obj_set_style_text_letter_space(p_ta, 0, LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_set_style_text_font(p_ta, ui::font_body, LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_add_event_cb(p_ta, pin_save, LV_EVENT_READY, nullptr);
  lv_obj_add_event_cb(p_ta, [](lv_event_t*) { msg(p_err, "", ui::color::danger); }, LV_EVENT_VALUE_CHANGED, nullptr);
  p_err = label(col, "", ui::font_small, ui::color::danger);
  msg(p_err, "", ui::color::danger);
  hint(col, "Le téléphone le demande une seule fois, au premier appairage.");
  lv_obj_t* bar = button_bar(col);
  ui::button(bar, "Au hasard", false, [](lv_event_t*) {
    char b[8];
    snprintf(b, sizeof b, "%06u", (unsigned)(100000 + sethw::random_u32() % 900000));
    lv_textarea_set_text(p_ta, b);
    ui::focus(p_ta);
  }, nullptr);
  lv_obj_t* s = ui::button(bar, "Enregistrer", true, pin_save, nullptr);
  lv_obj_set_flex_grow(s, 1);
  ui::focus(p_ta);
}
}  // namespace setui
