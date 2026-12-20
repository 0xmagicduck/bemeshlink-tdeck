// Réglages > Radio LoRa: presets, custom values, transmit power.
#include "settings_ui.h"
#include "settings_logic.h"
#include "core/mesh_api.h"
#include "settings_mesh.h"
#include <stdio.h>
#include <string.h>

namespace setui {

static void params_line(char* out, size_t n, float freq, float bw, int sf, int cr) {
  char f[16], b[16];
  setlogic::fmt_decimal(f, sizeof f, freq, 3);
  setlogic::fmt_decimal(b, sizeof b, bw, 2);
  snprintf(out, n, "%s MHz · %s kHz · SF%d · CR%d", f, b, sf, cr);
}

// ---- transmit power: applied 700 ms after the last step, so a run of taps writes flash once ----
static int s_tx = -1;
static lv_timer_t* s_tx_timer;
static lv_obj_t* s_tx_label;

static void tx_apply(lv_timer_t*) {
  s_tx_timer = nullptr;   // one-shot, LVGL deletes it
  mesh_api::RadioStats r = mesh_api::radio();
  if (s_tx >= setlogic::TX_MIN && s_tx != r.tx_power_dbm) mesh_api::set_radio(r.freq_mhz, r.bw_khz, r.sf, r.cr, (int8_t)s_tx);
  s_tx = -1;
}

static void tx_step(int d) {
  if (s_tx < 0) s_tx = mesh_api::radio().tx_power_dbm;
  int v = s_tx + d;
  if (v < setlogic::TX_MIN || v > setlogic::TX_MAX) return;
  s_tx = v;
  lv_label_set_text_fmt(s_tx_label, "%d dBm", s_tx);
  stepper_limits(s_tx_label, s_tx <= setlogic::TX_MIN, s_tx >= setlogic::TX_MAX);
  if (s_tx_timer) lv_timer_reset(s_tx_timer);
  else {
    s_tx_timer = lv_timer_create(tx_apply, 700, nullptr);
    lv_timer_set_repeat_count(s_tx_timer, 1);
  }
}

// ---- main radio page ----
static int s_pick;

static void preset_apply(bool yes, void*) {
  if (!yes) return;
  const setlogic::Preset& p = setlogic::PRESETS[s_pick];
  mesh_api::set_radio(p.freq, p.bw, p.sf, p.cr, mesh_api::radio().tx_power_dbm);
  char t[64];
  snprintf(t, sizeof t, "Radio réglée sur %s", p.name);
  ui::toast(t, ui::Toast::Ok);
  go(P_RADIO);
}

// Default scope: the region every flood uses unless a channel asks otherwise.
static lv_obj_t *s_scope_ta, *s_scope_msg;

static void scope_status(const char* region) {
  if (region[0]) lv_label_set_text_fmt(s_scope_msg, "Région #%s. Les canaux réglés sur « Réglage du nœud » l’utilisent ; "
                                       "les relais d’autres régions ne répètent pas.", region);
  else lv_label_set_text(s_scope_msg, "Tout le réseau : tous les relais répètent. Exemples de régions : be, be-bru.");
  lv_obj_set_style_text_color(s_scope_msg, ui::color::text_faint, 0);
}

static void scope_save(lv_event_t*) {
  char region[31];
  if (!setlogic::region_normalize(lv_textarea_get_text(s_scope_ta), region, sizeof region)) {
    lv_label_set_text(s_scope_msg, "Lettres sans accent, chiffres et tirets uniquement, 30 caractères au plus.");
    lv_obj_set_style_text_color(s_scope_msg, ui::color::danger, 0);
    return;
  }
  sethw::set_default_scope(region);
  lv_textarea_set_text(s_scope_ta, region);
  scope_status(region);
  ui::toast(region[0] ? "Portée enregistrée" : "Portée : tout le réseau");
}

static void preset_cb(lv_event_t* e) {
  s_pick = (int)(intptr_t)lv_event_get_user_data(e);
  const setlogic::Preset& p = setlogic::PRESETS[s_pick];
  mesh_api::RadioStats r = mesh_api::radio();
  if (setlogic::preset_match(r.freq_mhz, r.bw_khz, r.sf, r.cr) == s_pick) return;
  char title[48];
  snprintf(title, sizeof title, "Passer en %s ?", p.name);
  ui::confirm(title, "Vos voisins doivent utiliser les mêmes réglages, sinon vous ne les entendrez plus.", "Appliquer",
              preset_apply, nullptr);
}

void build_radio() {
  lv_obj_t* col = page("Radio LoRa");
  mesh_api::RadioStats r = mesh_api::radio();
  int cur = setlogic::preset_match(r.freq_mhz, r.bw_khz, r.sf, r.cr);

  // Summary: the frequency is what people compare with their neighbours.
  lv_obj_t* c = ui::card(col);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(c, 10, 0);
  lv_obj_set_style_pad_row(c, 2, 0);
  label(c, cur >= 0 ? setlogic::PRESETS[cur].name : "Réglages personnalisés", ui::font_small, ui::color::accent);
  char f[16], b[16], line[64];
  setlogic::fmt_decimal(f, sizeof f, r.freq_mhz, 3);
  snprintf(line, sizeof line, "%s MHz", f);
  label(c, line, ui::font_title, ui::color::text);
  setlogic::fmt_decimal(b, sizeof b, r.bw_khz, 2);
  snprintf(line, sizeof line, "%s kHz · SF%u · CR%u · %d dBm", b, r.sf, r.cr, r.tx_power_dbm);
  label(c, line, ui::font_small, ui::color::text_dim);

  ui::section(col, "Préréglages");
  for (int i = 0; i < setlogic::PRESET_COUNT; i++) {
    const setlogic::Preset& p = setlogic::PRESETS[i];
    params_line(line, sizeof line, p.freq, p.bw, p.sf, p.cr);
    ui::row(col, i == cur ? LV_SYMBOL_OK : "", p.name, line, nullptr, preset_cb, (void*)(intptr_t)i);
  }
  lv_obj_t* custom = nav_row(col, LV_SYMBOL_EDIT, "Personnaliser…", "Fréquence, largeur de bande, SF, CR", P_RADIO_CUSTOM);

  ui::section(col, "Émission");
  char tx[16];
  snprintf(tx, sizeof tx, "%d dBm", s_tx >= 0 ? s_tx : r.tx_power_dbm);
  s_tx_label = stepper(col, "Puissance", tx, [](lv_event_t*) { tx_step(-1); }, [](lv_event_t*) { tx_step(1); });
  int txv = s_tx >= 0 ? s_tx : r.tx_power_dbm;
  stepper_limits(s_tx_label, txv <= setlogic::TX_MIN, txv >= setlogic::TX_MAX);
  hint(col, "22 dBm, soit environ 160 mW, est le maximum du T-Deck. Baissez si vos voisins sont tout proches.");

  ui::section(col, "Portée par défaut");
  char scope[31];
  sethw::default_scope(scope, sizeof scope);
  s_scope_ta = ui::textarea(col, "Vide : tout le réseau", true);
  lv_textarea_set_max_length(s_scope_ta, 31);
  lv_textarea_set_text(s_scope_ta, scope);
  lv_obj_add_event_cb(s_scope_ta, scope_save, LV_EVENT_READY, nullptr);
  s_scope_msg = label(col, "", ui::font_small, ui::color::text_faint);
  lv_label_set_long_mode(s_scope_msg, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_scope_msg, lv_pct(100));
  scope_status(scope);

  // Back from the custom page: keep its row focused.
  if (page_before() == P_RADIO_CUSTOM) {
    lv_group_focus_obj(custom);
    lv_obj_scroll_to_view(custom, LV_ANIM_OFF);
  }
}

// ---- custom values ----
static lv_obj_t *c_freq, *c_bw, *c_sf, *c_cr, *c_msg;
static int c_bwi, c_sfv, c_crv;

static void custom_labels() {
  char b[16], t[24];
  setlogic::fmt_decimal(b, sizeof b, setlogic::BWS[c_bwi], 2);
  snprintf(t, sizeof t, "%s kHz", b);
  lv_label_set_text(c_bw, t);
  lv_label_set_text_fmt(c_sf, "SF%d", c_sfv);
  lv_label_set_text_fmt(c_cr, "4/%d", c_crv);
  stepper_limits(c_bw, c_bwi == 0, c_bwi == setlogic::BW_COUNT - 1);
  stepper_limits(c_sf, c_sfv == 5, c_sfv == 12);
  stepper_limits(c_cr, c_crv == 5, c_crv == 8);
}

static void custom_check() {
  float f;
  if (!setlogic::parse_decimal(lv_textarea_get_text(c_freq), f)) {
    lv_label_set_text(c_msg, "Saisissez la fréquence en MHz, par exemple 869,618.");
    lv_obj_set_style_text_color(c_msg, ui::color::danger, 0);
    return;
  }
  setlogic::RadioError e = setlogic::radio_check(f, setlogic::BWS[c_bwi], c_sfv, c_crv, setlogic::TX_MAX);
  if (e != setlogic::RADIO_OK) {
    lv_label_set_text(c_msg, setlogic::radio_error_text(e));
    lv_obj_set_style_text_color(c_msg, ui::color::danger, 0);
  } else if (!setlogic::in_eu868(f)) {
    lv_label_set_text(c_msg, "Hors de la bande européenne 863–870 MHz : vérifiez que c’est autorisé.");
    lv_obj_set_style_text_color(c_msg, ui::color::warn, 0);
  } else {
    lv_label_set_text(c_msg, "Le taux de codage peut différer des voisins ; le reste doit être identique.");
    lv_obj_set_style_text_color(c_msg, ui::color::text_dim, 0);
  }
}

static float s_cf;
static void custom_apply(bool yes, void*) {
  if (!yes) return;
  mesh_api::set_radio(s_cf, setlogic::BWS[c_bwi], c_sfv, c_crv, mesh_api::radio().tx_power_dbm);
  ui::toast("Radio reconfigurée", ui::Toast::Ok);
  go(P_RADIO);
}

static void custom_submit(lv_event_t*) {
  custom_check();
  if (!setlogic::parse_decimal(lv_textarea_get_text(c_freq), s_cf)) { ui::focus(c_freq); return; }
  if (setlogic::radio_check(s_cf, setlogic::BWS[c_bwi], c_sfv, c_crv, setlogic::TX_MAX) != setlogic::RADIO_OK) return;
  ui::confirm("Appliquer ces réglages ?", "Vos voisins doivent utiliser les mêmes réglages, sinon vous ne les entendrez plus.",
              "Appliquer", custom_apply, nullptr);
}

static void bump(int& v, int d, int lo, int hi) {
  if (v + d >= lo && v + d <= hi) v += d;
  custom_labels();
  custom_check();
}

void build_radio_custom() {
  lv_obj_t* col = page("Personnaliser");
  mesh_api::RadioStats r = mesh_api::radio();
  c_bwi = setlogic::bw_index(r.bw_khz);
  c_sfv = r.sf;
  c_crv = r.cr;

  // Frequency: label + field on one line, like the steppers below.
  lv_obj_t* fr = lv_obj_create(col);
  lv_obj_remove_style_all(fr);
  lv_obj_set_size(fr, lv_pct(100), 38);
  lv_obj_set_style_pad_left(fr, 8, 0);
  lv_obj_set_style_pad_right(fr, 4, 0);
  lv_obj_set_style_radius(fr, 8, 0);
  lv_obj_set_style_bg_opa(fr, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(fr, ui::color::surface, 0);
  lv_obj_set_flex_flow(fr, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(fr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(fr, 6, 0);
  lv_obj_remove_flag(fr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* fl = label(fr, "Fréquence", ui::font_body, ui::color::text);
  lv_obj_set_flex_grow(fl, 1);
  c_freq = ui::textarea(fr, "869,618", true);
  lv_obj_set_width(c_freq, 104);
  lv_obj_set_style_pad_ver(c_freq, 4, 0);
  lv_obj_set_style_text_align(c_freq, LV_TEXT_ALIGN_RIGHT, 0);
  lv_textarea_set_accepted_chars(c_freq, "0123456789.,");
  lv_textarea_set_max_length(c_freq, 8);
  char f[16];
  setlogic::fmt_decimal(f, sizeof f, r.freq_mhz, 3);
  lv_textarea_set_text(c_freq, f);
  label(fr, "MHz", ui::font_small, ui::color::text_dim);
  lv_obj_add_event_cb(c_freq, [](lv_event_t*) { custom_check(); }, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(c_freq, custom_submit, LV_EVENT_READY, nullptr);

  c_bw = stepper(col, "Largeur de bande", "", [](lv_event_t*) { bump(c_bwi, -1, 0, setlogic::BW_COUNT - 1); },
                 [](lv_event_t*) { bump(c_bwi, 1, 0, setlogic::BW_COUNT - 1); });
  c_sf = stepper(col, "Étalement", "", [](lv_event_t*) { bump(c_sfv, -1, 5, 12); },
                 [](lv_event_t*) { bump(c_sfv, 1, 5, 12); });
  c_cr = stepper(col, "Codage", "", [](lv_event_t*) { bump(c_crv, -1, 5, 8); },
                 [](lv_event_t*) { bump(c_crv, 1, 5, 8); });
  c_msg = hint(col, "");
  custom_labels();
  custom_check();
  lv_obj_t* bar = button_bar(col);
  lv_obj_t* b = ui::button(bar, "Appliquer…", true, custom_submit, nullptr);
  lv_obj_set_flex_grow(b, 1);
  ui::focus(c_freq);
}
}  // namespace setui
