// Galerie (hidden): every ui:: primitive on real-looking data, for design review and app authors.
// Open it from the developer console (open gallery) or the simulator (open:gallery).
#include "ui/ui.h"
#include "core/mesh_api.h"
#include <stdio.h>
#include <string.h>

static lv_obj_t* g_root;
static int g_page = -1;   // -1 = index

static void show(int page);

static void page_cb(lv_event_t* e) { show((int)(intptr_t)lv_event_get_user_data(e)); }

// ---- pages ----
static void page_type(lv_obj_t* col) {
  ui::section(col, "Échelle typographique");
  lv_obj_t* p = col;
  struct { const lv_font_t* f; const char* t; } s[] = {
      {ui::font_hero, "14:20"},
      {ui::font_display, "−92 dBm · 7,5 dB"},
      {ui::font_title, "Titre d’écran, 18 px"},
      {ui::font_body_strong, "Corps fort : Marie (Ixelles)"},
      {ui::font_body, "Corps : « Ça capte bien à Flagey ! » 😀👍"},
      {ui::font_small_strong, "PETIT FORT · SECTIONS, BADGES"},
      {ui::font_small, "Petit : détails, légendes, état — œ Œ ł ń ğ"},
      {ui::font_mono, "Mono 869.618 MHz · a0a1a2a3"},
  };
  for (auto& x : s) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, x.t);
    lv_obj_set_style_text_font(l, x.f, 0);
  }
  ui::section(col, "Couleurs");
  struct { lv_color_t c; const char* n; } c[] = {
      {ui::color::bg, "bg"}, {ui::color::surface, "surface"}, {ui::color::surface2, "surface2"},
      {ui::color::line, "line"}, {ui::color::text, "text"}, {ui::color::text_dim, "text_dim"},
      {ui::color::text_faint, "text_faint"}, {ui::color::accent, "accent"}, {ui::color::ok, "ok"},
      {ui::color::warn, "warn"}, {ui::color::danger, "danger"}, {ui::color::info, "info"},
  };
  lv_obj_t* grid = lv_obj_create(col);
  lv_obj_remove_style_all(grid);
  lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_gap(grid, ui::SP2, 0);
  for (auto& x : c) {
    lv_obj_t* sw = lv_obj_create(grid);
    lv_obj_remove_style_all(sw);
    lv_obj_set_size(sw, 68, 36);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sw, x.c, 0);
    lv_obj_set_style_radius(sw, 6, 0);
    lv_obj_set_style_border_width(sw, 1, 0);
    lv_obj_set_style_border_color(sw, ui::color::surface2, 0);
    lv_obj_t* l = lv_label_create(sw);
    lv_label_set_text(l, x.n);
    lv_obj_set_style_text_font(l, ui::font_small, 0);
    bool light = lv_color_brightness(x.c) > 128;
    lv_obj_set_style_text_color(l, light ? ui::color::on_accent : ui::color::text, 0);
    lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 6, -4);
  }
}

static void noop_cb(lv_event_t*) {}

static void page_rows(lv_obj_t* col) {
  ui::section(col, "Lignes");
  ui::row(col, LV_SYMBOL_BELL, "Ligne simple", nullptr, nullptr, noop_cb, nullptr);
  ui::row(col, ui::icon::TOWER, "BE-BRU-Atomium RPT", "Relais · direct · il y a 5 min", "−3,5 dB", noop_cb, nullptr);
  ui::row_nav(col, ui::icon::HASH, "#brussels", "Tom : on se voit au Mont des Arts ?", "12:04", noop_cb, nullptr);
  ui::row_nav(col, ui::icon::SLIDERS, "Préréglage radio", nullptr, "EU étroit", noop_cb, nullptr);
  ui::section(col, "Avec avatar et badge");
  lv_obj_t* r = ui::row_avatar(col, "Marie (Ixelles)", "Tu passes à quelle heure ?", nullptr, noop_cb, nullptr);
  ui::count_badge(r, 3);
  r = ui::row_avatar(col, "Tom Leuven", "Vu il y a 1 h · 3 sauts", nullptr, noop_cb, nullptr);
  ui::signal_glyph(r, 2);
  r = ui::row_avatar(col, "Sophie", "Hors de portée depuis 2 jours", nullptr, noop_cb, nullptr);
  ui::chip(r, "Hors ligne", ui::Tone::Neutral);
  ui::section(col, "Interrupteurs");
  ui::row_switch(col, ui::icon::LOCATION, "Partager ma position", "Toutes les 15 min sur #belgium", true, nullptr, nullptr);
  ui::row_switch(col, LV_SYMBOL_BLUETOOTH, "Bluetooth", "Pour l’app MeshCore du téléphone", false, nullptr, nullptr);
  ui::toggle(col, "Sons", true, nullptr, nullptr);
  ui::section(col, "Valeurs");
  ui::kv_row(col, "Fréquence", "869,618 MHz");
  ui::kv_row(col, "Bande · SF · CR", "62,5 kHz · 8 · 5");
  lv_obj_t* v = ui::kv_row(col, "Clé publique", "a0a1a2a3…bcbdbebf");
  lv_obj_set_style_text_font(v, ui::font_mono, 0);
}

static void page_controls(lv_obj_t* col) {
  ui::section(col, "Onglets");
  lv_obj_t* p = lv_obj_create(col);
  lv_obj_remove_style_all(p);
  lv_obj_set_size(p, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(p, ui::SP2, 0);
  static const char* const t[] = {"Contacts", "Relais", "Salons"};
  ui::tabs(p, t, 3, 0, nullptr, nullptr);
  ui::section(col, "Boutons");
  lv_obj_t* b = lv_obj_create(col);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_hor(b, ui::SP2, 0);
  lv_obj_set_style_pad_gap(b, ui::SP2, 0);
  ui::button(b, "Envoyer", true, noop_cb, nullptr);
  ui::button(b, "Plus tard", false, noop_cb, nullptr);
  ui::icon_button(b, ui::icon::MORE, noop_cb, nullptr);
  ui::danger_button(b, "Oublier", noop_cb, nullptr);
  ui::section(col, "Réglages numériques");
  ui::stepper(col, "Puissance", 22, 2, 22, 1, "%d dBm", nullptr, nullptr);
  ui::stepper(col, "Luminosité", 12, 1, 16, 1, "%d / 16", nullptr, nullptr, true);
  ui::section(col, "Étiquettes");
  lv_obj_t* c = lv_obj_create(col);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_hor(c, ui::SP2, 0);
  lv_obj_set_style_pad_gap(c, 6, 0);
  ui::chip(c, "En direct", ui::Tone::Accent);
  ui::chip(c, "Neutre");
  ui::chip(c, "En ligne", ui::Tone::Ok);
  ui::chip(c, "Batterie faible", ui::Tone::Warn);
  ui::chip(c, "Hors service", ui::Tone::Danger);
  ui::chip(c, "Info", ui::Tone::Info);
  ui::count_badge(c, 7);
  ui::count_badge(c, 120);
  ui::section(col, "Progression");
  lv_obj_t* pr = lv_obj_create(col);
  lv_obj_remove_style_all(pr);
  lv_obj_set_size(pr, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(pr, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_hor(pr, ui::SP2, 0);
  lv_obj_set_style_pad_row(pr, ui::SP1, 0);
  lv_obj_t* l = lv_label_create(pr);
  lv_label_set_text(l, "Téléchargement · 1,2 Mo sur 1,9 Mo");
  lv_obj_set_style_text_font(l, ui::font_small, 0);
  lv_obj_set_style_text_color(l, ui::color::text_dim, 0);
  ui::progress(pr, 64);
}

static bool demo_send(const char* text, void*) {
  char buf[96];
  snprintf(buf, sizeof buf, "Envoyé : %s", text);
  ui::toast(buf, ui::Toast::Ok);
  return true;
}

static void page_input(lv_obj_t* root, lv_obj_t* col) {
  ui::section(col, "Champ");
  lv_obj_t* p = lv_obj_create(col);
  lv_obj_remove_style_all(p);
  lv_obj_set_size(p, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_hor(p, ui::SP2, 0);
  lv_obj_set_style_pad_row(p, ui::SP2, 0);
  ui::textarea(p, "Nom du nœud", true);
  lv_obj_t* ta = ui::textarea(p, "Mot de passe Wi-Fi", true);
  lv_textarea_set_text(ta, "maison2026");
  lv_textarea_set_password_mode(ta, true);
  ui::section(col, "Rédaction");
  lv_obj_t* hint = lv_label_create(col);
  lv_label_set_text(hint, "Entrée envoie · le bouton sourire ouvre les emoji");
  lv_obj_set_style_text_font(hint, ui::font_small, 0);
  lv_obj_set_style_text_color(hint, ui::color::text_dim, 0);
  lv_obj_set_style_pad_left(hint, ui::SP2, 0);
  ui::composer(root, "Message à #brussels", 3, 140, demo_send, nullptr);
}

static void states_fill(lv_obj_t* area, int i) {
  lv_obj_clean(area);
  if (i == 0) {
    ui::empty_state(area, ui::icon::CHATS, "Aucun message", "Les messages de vos contacts et des salons apparaîtront ici.");
  } else if (i == 1) {
    ui::loading(area, "Recherche des relais proches…");
  } else if (i == 2) {
    lv_obj_t* e = ui::empty_state(area, LV_SYMBOL_WARNING, "bemeshlink.app ne répond pas", "Vérifiez le Wi-Fi puis réessayez.");
    lv_obj_set_style_text_color(lv_obj_get_child(e, 0), ui::color::danger, 0);
    ui::button(e, "Réessayer", false, nullptr, nullptr);
  } else {
    ui::empty_state(area, LV_SYMBOL_WIFI, "Hors ligne", "Les données du réseau viennent de bemeshlink.app. Connectez le Wi-Fi dans Réglages.");
  }
}

static void page_states(lv_obj_t* root) {
  static const char* const t[] = {"Vide", "Chargement", "Erreur", "Hors ligne"};
  lv_obj_t* p = lv_obj_create(root);
  lv_obj_remove_style_all(p);
  lv_obj_set_size(p, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(p, ui::SP1, 0);
  lv_obj_set_style_pad_top(p, ui::SP1, 0);
  lv_obj_t* area = lv_obj_create(root);
  lv_obj_remove_style_all(area);
  lv_obj_set_width(area, lv_pct(100));
  lv_obj_set_flex_grow(area, 1);
  lv_obj_remove_flag(area, LV_OBJ_FLAG_SCROLLABLE);
  ui::tabs(p, t, 4, 0, [](lv_event_t* e) {
    states_fill((lv_obj_t*)lv_event_get_user_data(e), ui::tabs_active((lv_obj_t*)lv_event_get_current_target(e)));
  }, area);
  states_fill(area, 0);
}

static void page_glyphs(lv_obj_t* col) {
  ui::section(col, "Signal · batterie");
  lv_obj_t* r = lv_obj_create(col);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 10, 0);
  for (int i = -1; i <= 4; i++) ui::signal_glyph(r, i);
  int lv[] = {100, 64, 22, 8};
  for (int v : lv) ui::battery_glyph_set(ui::battery_glyph(r), v, false);
  ui::battery_glyph_set(ui::battery_glyph(r), 45, true);
  ui::section(col, "Avatars");
  lv_obj_t* a = lv_obj_create(col);
  lv_obj_remove_style_all(a);
  lv_obj_set_size(a, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(a, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(a, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(a, 6, 0);
  const char* names[] = {"Marie (Ixelles)", "Tom Leuven", "Sophie", "BE-BRU-Flagey RPT", "Room Bxl Mesh", "Élise", "Jan"};
  for (auto n : names) ui::avatar(a, n, 28);
  ui::avatar(a, "Arborisis T-Deck", 40);
  ui::section(col, "Marque · QR");
  lv_obj_t* m = lv_obj_create(col);
  lv_obj_remove_style_all(m);
  lv_obj_set_size(m, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(m, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(m, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(m, ui::SP3, 0);
  ui::chirp_mark(m, 64, true);
  ui::chirp_mark(m, 32, true);
  ui::chirp_mark(m, 20, false);
  ui::qr(m, "https://bemeshlink.app", 96);
}

static void confirm_done(bool yes, void*) { ui::toast(yes ? "Contact oublié" : "Rien n’a changé", yes ? ui::Toast::Ok : ui::Toast::Info); }
static void menu_done(int i, void*) {
  static const char* const what[] = {"Répondre", "Copier", "Réagir", "Supprimer"};
  if (i == 2) { ui::emoji_picker([](const char* e, void*) { if (e) ui::toast(e); }, nullptr); return; }
  if (i >= 0) ui::toast(what[i]);
}

static void page_overlays(lv_obj_t* col) {
  ui::section(col, "Notifications");
  ui::row(col, ui::icon::INFO, "Info", "Annonce envoyée à tout le réseau", nullptr,
          [](lv_event_t*) { ui::toast("Annonce envoyée à tout le réseau"); }, nullptr);
  ui::row(col, LV_SYMBOL_OK, "Succès", nullptr, nullptr, [](lv_event_t*) { ui::toast("Message remis à Marie", ui::Toast::Ok); }, nullptr);
  ui::row(col, LV_SYMBOL_WARNING, "Avertissement", nullptr, nullptr,
          [](lv_event_t*) { ui::toast("Batterie faible : 9 %", ui::Toast::Warn); }, nullptr);
  ui::row(col, LV_SYMBOL_CLOSE, "Erreur", nullptr, nullptr,
          [](lv_event_t*) { ui::toast("Pas de réponse après 3 essais", ui::Toast::Error); }, nullptr);
  ui::section(col, "Dialogues");
  ui::row(col, LV_SYMBOL_TRASH, "Confirmation destructive", nullptr, nullptr, [](lv_event_t*) {
    ui::confirm("Oublier Tom Leuven ?", "Ses messages restent, mais il faudra un nouvel advert pour lui écrire.", "Oublier",
                confirm_done, nullptr, true);
  }, nullptr);
  ui::row(col, LV_SYMBOL_OK, "Confirmation simple", nullptr, nullptr, [](lv_event_t*) {
    ui::confirm("Envoyer un advert ?", "Tout le réseau saura que ce nœud est en ligne.", "Envoyer", confirm_done, nullptr);
  }, nullptr);
  ui::row(col, ui::icon::MORE, "Menu contextuel", nullptr, nullptr, [](lv_event_t*) {
    static const ui::MenuItem items[] = {
        {ui::icon::REPLY, "Répondre", false}, {LV_SYMBOL_COPY, "Copier le texte", false},
        {ui::icon::SMILE, "Réagir", false}, {LV_SYMBOL_TRASH, "Supprimer", true}};
    ui::menu("Message de Marie", items, 4, menu_done, nullptr);
  }, nullptr);
  ui::row(col, ui::icon::SMILE, "Emoji", nullptr, nullptr, [](lv_event_t*) {
    ui::emoji_picker([](const char* e, void*) { if (e) ui::toast(e); }, nullptr);
  }, nullptr);
  ui::section(col, "Accueil et barre d’état");
  ui::row_switch(col, LV_SYMBOL_ENVELOPE, "Simuler de l’activité", "3 messages non lus, wardrive en cours", ui::badge("messages") > 0,
                 [](lv_event_t* e) {
                   bool on = lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED);
                   ui::set_badge("messages", on ? 3 : 0);
                   ui::set_activity("wardrive", on ? "WD 12 pts" : nullptr);
                 }, nullptr);
}

// ---- sample list -> detail (how an app screen should feel) ----
static mesh_api::Contact g_sel;

static const char* type_name(uint8_t t) {
  return t == mesh_api::TYPE_REPEATER ? "Relais" : t == mesh_api::TYPE_ROOM ? "Salon" : t == mesh_api::TYPE_SENSOR ? "Capteur" : "Contact";
}
static void ago(uint32_t s, char* out, int n) {
  if (s < 60) snprintf(out, n, "à l’instant");
  else if (s < 3600) snprintf(out, n, "il y a %u min", (unsigned)(s / 60));
  else if (s < 86400) snprintf(out, n, "il y a %u h", (unsigned)(s / 3600));
  else snprintf(out, n, "il y a %u j", (unsigned)(s / 86400));
}

static void detail_cb(lv_event_t* e) {
  mesh_api::contact_at((int)(intptr_t)lv_event_get_user_data(e), g_sel);
  show(8);
}

static void page_list(lv_obj_t* col) {
  int n = mesh_api::contact_count();
  uint32_t now = mesh_api::now();
  for (int pass = 0; pass < 2; pass++) {
    ui::section(col, pass ? "Relais et salons" : "Contacts");
    for (int i = 0; i < n; i++) {
      mesh_api::Contact c;
      mesh_api::contact_at(i, c);
      if ((c.type == mesh_api::TYPE_CHAT) == (pass == 1)) continue;
      char d[64], a[24];
      ago(now - c.last_heard, a, sizeof a);
      if (c.path_len < 0) snprintf(d, sizeof d, "%s · route inconnue", a);
      else if (c.path_len == 0) snprintf(d, sizeof d, "%s · direct", a);
      else snprintf(d, sizeof d, "%s · %d saut%s", a, c.path_len, c.path_len > 1 ? "s" : "");
      lv_obj_t* r = ui::row_avatar(col, c.name, d, nullptr, detail_cb, (void*)(intptr_t)i);
      if (c.favourite) {
        lv_obj_t* s = lv_label_create(r);
        lv_label_set_text(s, ui::icon::STAR);
        lv_obj_set_style_text_font(s, ui::font_small, 0);
        lv_obj_set_style_text_color(s, ui::color::accent, 0);
        lv_obj_set_style_text_color(s, ui::color::on_accent, LV_STATE_USER_1);
      }
      if (now - c.last_heard < 3600) ui::signal_glyph(r, c.path_len == 0 ? 4 : c.path_len == 1 ? 3 : 2);
    }
  }
}

static void page_detail(lv_obj_t* root, lv_obj_t* col) {
  uint32_t now = mesh_api::now();
  lv_obj_t* top = lv_obj_create(col);
  lv_obj_remove_style_all(top);
  lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(top, ui::SP2, 0);
  lv_obj_set_style_pad_ver(top, ui::SP2, 0);
  lv_obj_set_style_pad_column(top, ui::SP3, 0);
  ui::avatar(top, g_sel.name, 44);
  lv_obj_t* who = lv_obj_create(top);
  lv_obj_remove_style_all(who);
  lv_obj_set_size(who, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(who, 1);
  lv_obj_set_flex_flow(who, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(who, ui::SP1, 0);
  lv_obj_t* nm = lv_label_create(who);
  lv_label_set_text(nm, g_sel.name);
  lv_obj_set_style_text_font(nm, ui::font_title, 0);
  lv_obj_t* tags = lv_obj_create(who);
  lv_obj_remove_style_all(tags);
  lv_obj_set_size(tags, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(tags, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(tags, 6, 0);
  ui::chip(tags, type_name(g_sel.type));
  if (now - g_sel.last_heard < 3600) ui::chip(tags, "Actif", ui::Tone::Ok);
  if (g_sel.favourite) ui::chip(tags, "Favori", ui::Tone::Accent);

  lv_obj_t* st = lv_obj_create(col);
  lv_obj_remove_style_all(st);
  lv_obj_set_size(st, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(st, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_hor(st, ui::SP2, 0);
  lv_obj_set_style_pad_ver(st, ui::SP1, 0);
  char buf[32], a[24];
  ui::stat(st, "SNR (dB)", "7,25");
  snprintf(buf, sizeof buf, "%d", g_sel.path_len);
  if (g_sel.path_len <= 0) ui::stat(st, "chemin", g_sel.path_len < 0 ? "Inconnu" : "Direct");
  else ui::stat(st, g_sel.path_len > 1 ? "sauts" : "saut", buf);
  uint32_t s = now - g_sel.last_heard;
  if (s < 3600) snprintf(a, sizeof a, "%u min", (unsigned)(s / 60));
  else if (s < 86400) snprintf(a, sizeof a, "%u h", (unsigned)(s / 3600));
  else snprintf(a, sizeof a, "%u j", (unsigned)(s / 86400));
  ui::stat(st, "dernier signe", a);
  for (uint32_t i = 0; i < lv_obj_get_child_count(st); i++) lv_obj_set_flex_grow(lv_obj_get_child(st, i), 1);
  ui::section(col, "Détails");
  char key[24];
  snprintf(key, sizeof key, "%02x%02x%02x%02x…%02x%02x", g_sel.pub_key[0], g_sel.pub_key[1], g_sel.pub_key[2],
           g_sel.pub_key[3], g_sel.pub_key[30], g_sel.pub_key[31]);
  lv_obj_t* k = ui::kv_row(col, "Clé", key);
  lv_obj_set_style_text_font(k, ui::font_mono, 0);
  if (g_sel.lat_e6 || g_sel.lon_e6) {
    snprintf(buf, sizeof buf, "%.4f, %.4f", g_sel.lat_e6 / 1e6, g_sel.lon_e6 / 1e6);
    ui::kv_row(col, "Position", buf);
  } else {
    ui::kv_row(col, "Position", "non partagée");
  }
  lv_obj_t* bar = ui::action_bar(root, nullptr);
  ui::icon_button(bar, ui::icon::MORE, nullptr, nullptr);
  ui::button(bar, "Itinéraire", false, nullptr, nullptr);
  lv_obj_t* msg = ui::button(bar, "Écrire", true, nullptr, nullptr);
  ui::focus(msg);
}

// ---- index ----
static const char* const k_pages[] = {"Typographie et couleurs", "Lignes et listes", "Contrôles", "Saisie",
                                      "États", "Glyphes et marque", "Superpositions", "Exemple : liste et détail"};

static void show(int page) {
  g_page = page;
  lv_group_remove_all_objs(ui::group());   // before deleting: removing a focused object refocuses
  lv_obj_clean(g_root);
  const char* title = page < 0 ? "Galerie" : page == 8 ? type_name(g_sel.type) : k_pages[page];
  if (page == 7) title = "Nœuds";
  ui::header(g_root, title, page < 0 ? "design" : nullptr);
  if (page == 4) { page_states(g_root); return; }
  lv_obj_t* col = page == 0 || page == 5 ? ui::reader(g_root) : ui::column(g_root);
  switch (page) {
    case 0: page_type(col); break;
    case 1: page_rows(col); break;
    case 2: page_controls(col); break;
    case 3: page_input(g_root, col); break;
    case 5: page_glyphs(col); break;
    case 6: page_overlays(col); break;
    case 7: page_list(col); break;
    case 8: page_detail(g_root, col); break;
    default:
      for (int i = 0; i < 8; i++)
        ui::row_nav(col, nullptr, k_pages[i], nullptr, nullptr, page_cb, (void*)(intptr_t)i);
  }
}

static void create(lv_obj_t* root) {
  g_root = root;
  show(-1);
}
static void destroy() { g_root = nullptr; g_page = -1; }
static bool on_back() {
  if (g_page < 0) return false;
  show(g_page == 8 ? 7 : -1);
  return true;
}

App app_gallery = {"gallery", "Galerie", LV_SYMBOL_IMAGE, 0, create, destroy, on_back, nullptr, nullptr, true};
