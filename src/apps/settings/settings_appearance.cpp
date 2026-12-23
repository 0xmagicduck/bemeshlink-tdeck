// Réglages > Apparence (accent colour and canvas, with a live preview) and Accueil (launcher keys and
// the hero's right column).
#include "settings_ui.h"
#include "core/settings.h"
#include "ui/app.h"
#include "ui/home_layout.h"
#include "ui/palette.h"
#include <stdio.h>
#include <string.h>

namespace setui {

using ui::palette::ACCENTS;
using ui::palette::CANVASES;

// ---------------- Apparence ----------------
static int g_picked = -1;   // control to focus again after the page is rebuilt: swatch, then 100 + canvas

static lv_obj_t* box(lv_obj_t* parent, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}
static void fill(lv_obj_t* o, lv_color_t c, int radius) {
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_radius(o, radius, 0);
}

// What the colours look like together: the focused row, a plain row, the badge and the status hues.
static void preview(lv_obj_t* col) {
  lv_obj_t* c = box(col, lv_pct(100), 74);
  fill(c, ui::color::bg, 8);
  lv_obj_set_style_border_width(c, 1, 0);
  lv_obj_set_style_border_color(c, ui::color::line, 0);
  lv_obj_t* sel = box(c, 196, 28);
  fill(sel, ui::color::accent, 6);
  lv_obj_set_pos(sel, 6, 6);
  lv_obj_align(label(sel, LV_SYMBOL_ENVELOPE "  Ligne choisie", ui::font_body, ui::color::on_accent), LV_ALIGN_LEFT_MID, 8, 0);
  lv_obj_t* plain = box(c, 196, 30);
  fill(plain, ui::color::surface, 6);
  lv_obj_set_pos(plain, 6, 37);
  lv_obj_align(label(plain, "Relais Atomium", ui::font_body, ui::color::text), LV_ALIGN_TOP_LEFT, 8, 1);
  lv_obj_align(label(plain, "entendu il y a 2 min", ui::font_small, ui::color::text_dim), LV_ALIGN_BOTTOM_LEFT, 8, 0);
  lv_obj_align(ui::count_badge(c, 3), LV_ALIGN_TOP_RIGHT, -10, 8);
  lv_obj_align(label(c, "En ligne", ui::font_small, ui::color::ok), LV_ALIGN_TOP_RIGHT, -10, 27);
  lv_obj_align(label(c, "Hors ligne", ui::font_small, ui::color::danger), LV_ALIGN_TOP_RIGHT, -10, 46);
}

static void swatch_cb(lv_event_t* e) {
  g_picked = (int)(intptr_t)lv_event_get_user_data(e);
  ui::theme::set(g_picked, ui::theme::canvas());
  go(P_APPEAR);
}
static void canvas_cb(lv_event_t* e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  g_picked = 100 + i;
  ui::theme::set(ui::theme::accent(), i);
  go(P_APPEAR);
}

void build_appearance() {
  if (page_before() != P_APPEAR) g_picked = -1;
  lv_obj_t* col = page("Apparence");
  lv_obj_set_style_pad_row(col, 0, 0);
  preview(col);

  char title[64];
  snprintf(title, sizeof title, "Couleur · %s", ACCENTS[ui::theme::accent()].name);
  ui::section(col, title);
  lv_obj_t* line = box(col, lv_pct(100), 36);
  lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(line, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  bool light = CANVASES[ui::theme::canvas()].light;
  lv_obj_t* focus = nullptr;
  for (int i = 0; i < ui::palette::ACCENT_COUNT; i++) {
    uint32_t hue = light ? ACCENTS[i].light : ACCENTS[i].dark;
    lv_obj_t* s = box(line, 30, 30);
    fill(s, lv_color_hex(hue), LV_RADIUS_CIRCLE);
    lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_outline_width(s, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(s, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(s, ui::color::text, LV_STATE_FOCUSED);
    if (i == ui::theme::accent())
      lv_obj_center(label(s, LV_SYMBOL_OK, ui::font_body, lv_color_hex(ui::palette::on_color(hue))));
    lv_obj_add_event_cb(s, swatch_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    lv_group_add_obj(ui::group(), s);
    if (g_picked == i || (g_picked < 0 && i == ui::theme::accent())) focus = s;
  }

  ui::section(col, "Fond");
  for (int i = 0; i < ui::palette::CANVAS_COUNT; i++) {
    lv_obj_t* r = ui::row(col, nullptr, CANVASES[i].name, nullptr, i == ui::theme::canvas() ? LV_SYMBOL_OK : nullptr,
                          canvas_cb, (void*)(intptr_t)i);
    if (g_picked == 100 + i) focus = r;
  }
  hint(col, "La carte reste sombre, quel que soit le fond.");
  if (focus) focus_restore(focus);
}

// ---------------- Accueil ----------------
static ui::HomeApp g_order[ui::HOME_MAX];
static const char* g_ids[ui::HOME_MAX];
static App* g_apps[ui::HOME_MAX];
static int g_n, g_row;   // app being edited

static void load_order() {
  g_n = 0;
  for (int i = 0; i < APP_COUNT && g_n < ui::HOME_MAX; i++)
    if (!APPS[i]->hidden) { g_apps[g_n] = APPS[i]; g_ids[g_n++] = APPS[i]->id; }
  char saved[160];
  settings::get_str("home_apps", saved, sizeof saved);
  g_n = ui::home_parse(saved, g_ids, g_n, "settings", g_order);
}

static void save_order() {
  char out[160];
  ui::home_format(g_order, g_n, g_ids, out, sizeof out);
  settings::set_str("home_apps", out);
}

static void app_menu_cb(int choice, void*) {
  if (choice < 0) return;
  int to = choice == 0 ? g_row - 1 : choice == 1 ? g_row + 1 : g_row;
  if (to < 0 || to >= g_n) return;
  if (choice == 2) g_order[g_row].hidden = !g_order[g_row].hidden;
  ui::HomeApp a = g_order[g_row];
  g_order[g_row] = g_order[to];
  g_order[to] = a;
  g_row = to;
  save_order();
  go(P_HOME);
}

static void app_row_cb(lv_event_t* e) {
  g_row = (int)(intptr_t)lv_event_get_user_data(e);
  App* a = g_apps[g_order[g_row].index];
  const ui::MenuItem items[] = {
    {LV_SYMBOL_UP, "Monter", false},
    {LV_SYMBOL_DOWN, "Descendre", false},
    {g_order[g_row].hidden ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE,
     g_order[g_row].hidden ? "Afficher" : "Masquer", false},
  };
  ui::menu(a->name, items, strcmp(a->id, "settings") ? 3 : 2, app_menu_cb, nullptr);   // Réglages stays
}

void build_home() {
  bool again = page_before() == P_HOME;
  load_order();
  lv_obj_t* col = page("Accueil");
  ui::section(col, "Colonne de droite");
  bool score = settings::get_int("home_hero", 0) == 1;
  lv_obj_t* hero = ui::row(col, ui::icon::SLIDERS, score ? "Score du réseau" : "Activité radio",
                           score ? "Vu par l’app Réseau ; sinon l’activité radio" : "Paquets entendus en 30 min", nullptr,
                           [](lv_event_t*) {
                             settings::set_int("home_hero", settings::get_int("home_hero", 0) != 1);
                             g_row = -1;
                             go(P_HOME);
                           }, nullptr);
  ui::section(col, "Applications");
  lv_obj_set_style_pad_hor(hint(col, "Entrée : déplacer ou masquer."), 8, 0);   // on the 12 px text line
  for (int i = 0; i < g_n; i++) {
    App* a = g_apps[g_order[i].index];
    lv_obj_t* r = ui::row(col, a->icon, a->name, nullptr, g_order[i].hidden ? "Masquée" : nullptr, app_row_cb,
                          (void*)(intptr_t)i);
    if (again && i == g_row) focus_restore(r);
  }
  if (again && g_row < 0) focus_restore(hero);
}
}  // namespace setui
