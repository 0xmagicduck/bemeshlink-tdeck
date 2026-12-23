// Mise à jour: checks bemeshlink.app for signed firmware (at boot once Wi-Fi is up, then every 6 h),
// installs it over Wi-Fi with progress and cancel, and confirms a new firmware after 60 s of normal
// running (core/ota.h goes back to the previous one after three boots that never got there).
// Manifest format and release procedure: docs/RELEASES.md. Persistence: a few NVS keys, no SPIFFS.
#include "ui/ui.h"
#include "core/power.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/ota.h"
#include "core/settings.h"
#include "core/sys.h"
#include "ota_manifest.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

// ---------------------------------------------------------------- model (lives across screens)

enum CheckErr : uint8_t { CE_NONE, CE_OFFLINE, CE_NETWORK, CE_UNPUBLISHED, CE_SERVER, CE_INVALID, CE_SIGNATURE };

static const uint32_t AUTO_FIRST_MS = 15000;              // first check, once Wi-Fi had time to join
static const uint32_t AUTO_EVERY_MS = 6u * 3600u * 1000u;
static const uint32_t AUTO_RETRY_MS = 30u * 60u * 1000u;  // after a failed automatic check
static const size_t MANIFEST_MAX = 8192;

static struct {
  bool checking;
  uint8_t err;                  // CheckErr of the last check
  int http;                     // status behind CE_SERVER
  uint32_t seq;                 // drops answers to a request made for another channel
  bool have;                    // m holds a verified manifest for the current channel
  otam::Manifest m;             // url resolved
  uint32_t checked_ms;          // last successful check in this boot, 0 = none
  uint32_t next_auto_ms = AUTO_FIRST_MS;
  bool installing;              // the job screen stays up until the user dismisses it
  uint32_t started_ms;          // download start, for the time left
  ota::Phase last_phase;
  uint32_t activity_ms;
  bool unconfirmed;
  uint64_t toasted_build;       // one "available" toast per version and boot
} S;

static const char* channel() { return settings::get_int("ota_chan", 0) ? "beta" : "stable"; }
static const char* channel_label() { return settings::get_int("ota_chan", 0) ? "Bêta" : "Stable"; }
static bool after(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

static bool skipped(const otam::Manifest& m) {   // this version already failed to start here
  char v[25];
  settings::get_str("ota_skip", v, sizeof v);
  return m.version == v;
}
static bool newer() {
  return S.have && S.m.build > otam::version_code(ota::running_version());
}
static bool offer() { return newer() && !skipped(S.m); }

static void update_badge() {
  bool ready = ota::progress().phase == ota::Phase::Ready;
  ui::set_badge("update", offer() || ready ? 1 : 0);
}

// ---------------------------------------------------------------- screen state

enum View : uint8_t { V_MAIN, V_NOTES, V_CHANNEL };
static View g_view;
static lv_obj_t* g_root;
static lv_timer_t* g_timer;
static uint32_t g_sig;                       // what the screen shows; rebuilt when it changes
static lv_obj_t *g_pct, *g_bar, *g_detail;   // live parts of the progress screen
static lv_obj_t* g_sub;                      // live subtitle of the main screen
static void render();
static void tick(lv_timer_t*);

// ---------------------------------------------------------------- check

static void on_manifest(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != S.seq) return;
  S.checking = false;
  S.http = r.status;
  S.err = r.status <= 0 ? CE_NETWORK : r.status == 404 ? CE_UNPUBLISHED : r.status != 200 ? CE_SERVER : CE_NONE;
  otam::Manifest m;
  if (S.err == CE_NONE) {
    if (r.body.size() > MANIFEST_MAX || otam::parse(r.body.data(), r.body.size(), channel(), m) != otam::Err::Ok) {
      S.err = CE_INVALID;
    } else {
      std::string msg = otam::signed_message(m);
      std::string base = std::string(net::api_base()) + "/firmware/tdeck-plus/" + channel() + "/manifest.json";
      m.url = otam::resolve_url(base.c_str(), m.url.c_str());
      if (!ota::verify(msg.data(), msg.size(), m.sig)) S.err = CE_SIGNATURE;   // never offered, never shown
      else if (m.url.empty()) S.err = CE_INVALID;
    }
  }
  ota::Phase ph = ota::progress().phase;
  bool busy = ph == ota::Phase::Downloading || ph == ota::Phase::Verifying || ph == ota::Phase::Ready;
  if (S.err == CE_NONE && !busy) {   // keep describing the image being installed
    S.m = m;
    S.have = true;
    S.checked_ms = sys::millis();
    if (mesh_api::now() > 1700000000u) settings::set_int("ota_last", (int32_t)mesh_api::now());
  } else if (S.err == CE_UNPUBLISHED) {
    S.have = false;
  }
  S.next_auto_ms = sys::millis() + (S.err == CE_NONE ? AUTO_EVERY_MS : AUTO_RETRY_MS);
  update_badge();
  if (offer() && S.toasted_build != S.m.build && !g_root) {
    S.toasted_build = S.m.build;
    char t[64];
    snprintf(t, sizeof t, "BeMeshLink %s est disponible.", S.m.version.c_str());
    ui::toast(t, ui::Toast::Info);
  }
  if (g_root) render();
}

static void check() {
  if (S.checking) return;
  if (net::state() != net::State::Online) {
    S.err = CE_OFFLINE;
    return;
  }
  S.checking = true;
  S.seq++;
  std::string url = std::string(net::api_base()) + "/firmware/tdeck-plus/" + channel() + "/manifest.json";
  net::request("GET", url.c_str(), "", nullptr, on_manifest, (void*)(uintptr_t)S.seq);
}

// ---------------------------------------------------------------- install

static void start_install() {
  uint8_t pct;
  uint8_t need = S.m.min_battery;
  if (!ota::power_ok(need, &pct)) {
    char t[96];
    snprintf(t, sizeof t, "Batterie à %u %% : branchez le T-Deck pour installer (%u %% minimum).", pct, need);
    ui::toast(t, ui::Toast::Warn);
    return;
  }
  if (net::state() != net::State::Online) {
    ui::toast("Connectez le Wi-Fi pour installer la mise à jour.", ui::Toast::Warn);
    return;
  }
  ota::clear();
  if (!ota::start(S.m.url.c_str(), S.m.size, S.m.sha256, S.m.version.c_str())) {
    ui::toast("Une installation est déjà en cours.", ui::Toast::Warn);
    return;
  }
  S.installing = true;
  S.started_ms = sys::millis();
  g_view = V_MAIN;
  render();
}

static void ask_install(lv_event_t*) {
  if (!S.have) return;
  char title[48], text[200];
  snprintf(title, sizeof title, "Installer %s ?", S.m.version.c_str());
  snprintf(text, sizeof text, "%s à télécharger. Le T-Deck reste utilisable et ne redémarre qu’avec votre accord.",
           otam::fmt_size(S.m.size).c_str());
  ui::confirm(title, text, "Installer", [](bool yes, void*) { if (yes) start_install(); }, nullptr);
}

static const char* error_text(ota::Error e) {
  switch (e) {
    case ota::Error::Offline: return "Le Wi-Fi s’est déconnecté avant le début du téléchargement.";
    case ota::Error::Busy: return "Le T-Deck manque de mémoire pour télécharger maintenant.";
    case ota::Error::Http: return "Le serveur n’a pas fourni le bon fichier.";
    case ota::Error::Network: return "La connexion a été interrompue pendant le téléchargement.";
    case ota::Error::TooBig: return "Cette version est trop grande pour ce T-Deck.";
    case ota::Error::Flash: return "L’écriture en mémoire a échoué.";
    case ota::Error::Hash: return "Le fichier reçu ne correspond pas à la version signée. Il a été écarté.";
    case ota::Error::Image: return "Le fichier reçu n’est pas un firmware valide. Il a été écarté.";
    default: return "Le téléchargement s’est arrêté.";
  }
}

// ---------------------------------------------------------------- local widgets
// Stand-ins for the shared kit the design branch is adding (ui::page, action_bar, progress, kv_row);
// same signatures, so they can be swapped for ui:: calls when it lands.

namespace kit {
constexpr int PAD = 12;

lv_obj_t* page(lv_obj_t* root) {
  lv_obj_t* p = lv_obj_create(root);
  lv_obj_remove_style_all(p);
  lv_obj_set_width(p, lv_pct(100));
  lv_obj_set_flex_grow(p, 1);
  lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_hor(p, PAD, 0);
  lv_obj_set_style_pad_ver(p, 8, 0);
  lv_obj_set_style_pad_row(p, 8, 0);
  lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_scroll_dir(p, LV_DIR_VER);
  lv_obj_add_flag(p, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  return p;
}

lv_obj_t* action_bar(lv_obj_t* root, const char* hint) {
  lv_obj_t* b = lv_obj_create(root);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), 40);
  lv_obj_set_style_pad_hor(b, PAD, 0);
  lv_obj_set_style_pad_column(b, 8, 0);
  lv_obj_set_style_border_side(b, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_border_color(b, ui::color::line, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* h = lv_label_create(b);
  lv_label_set_text(h, hint ? hint : "");
  lv_obj_set_flex_grow(h, 1);
  lv_label_set_long_mode(h, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_font(h, ui::font_small, 0);
  lv_obj_set_style_text_color(h, ui::color::text_faint, 0);
  return b;
}

lv_obj_t* progress(lv_obj_t* parent, int value) {
  lv_obj_t* bar = lv_bar_create(parent);
  lv_obj_set_size(bar, lv_pct(100), 6);
  lv_obj_set_style_radius(bar, 3, 0);
  lv_obj_set_style_radius(bar, 3, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, ui::color::surface2, 0);
  lv_obj_set_style_bg_color(bar, ui::color::accent, LV_PART_INDICATOR);
  lv_bar_set_range(bar, 0, 1000);
  lv_bar_set_value(bar, value, LV_ANIM_OFF);
  return bar;
}

lv_obj_t* kv_row(lv_obj_t* list, const char* key, const char* value) {
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(r, 8, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* k = lv_label_create(r);
  lv_label_set_text(k, key);
  lv_obj_set_style_text_font(k, ui::font_small, 0);
  lv_obj_set_style_text_color(k, ui::color::text_faint, 0);
  lv_obj_t* v = lv_label_create(r);
  lv_label_set_text(v, value);
  lv_obj_set_style_text_font(v, ui::font_small, 0);
  lv_obj_set_style_text_color(v, ui::color::text_dim, 0);
  return v;
}
}  // namespace kit

// Round status mark: a symbol on a tinted disc.
static lv_obj_t* mark(lv_obj_t* parent, const char* sym, lv_color_t tone, int size = 32) {
  lv_obj_t* m = lv_obj_create(parent);
  lv_obj_remove_style_all(m);
  lv_obj_set_size(m, size, size);
  lv_obj_set_style_radius(m, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(m, LV_OPA_20, 0);
  lv_obj_set_style_bg_color(m, tone, 0);
  lv_obj_remove_flag(m, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* l = lv_label_create(m);
  lv_label_set_text(l, sym);
  lv_obj_set_style_text_color(l, tone, 0);
  lv_obj_center(l);
  return m;
}

// Status block: mark, title, subtitle (returned for live updates) and an optional quieter note, all
// in one text column so their left edges line up.
static lv_obj_t* status(lv_obj_t* parent, const char* sym, lv_color_t tone, const char* title, const char* sub,
                        lv_color_t sub_color = ui::color::text_dim, const char* note = nullptr) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(row, 12, 0);
  lv_obj_set_style_pad_bottom(row, 4, 0);
  lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  mark(row, sym, tone);
  lv_obj_t* col = lv_obj_create(row);
  lv_obj_remove_style_all(col);
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 2, 0);
  lv_obj_set_style_pad_top(col, (32 - lv_font_get_line_height(ui::font_title)) / 2, 0);   // title centred on the mark
  lv_obj_t* t = lv_label_create(col);
  lv_label_set_text(t, title);
  lv_obj_set_width(t, lv_pct(100));
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(t, ui::font_title, 0);
  lv_obj_set_style_text_color(t, ui::color::text, 0);
  lv_obj_t* s = lv_label_create(col);
  lv_label_set_text(s, sub);
  lv_obj_set_width(s, lv_pct(100));
  lv_label_set_long_mode(s, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(s, ui::font_small, 0);
  lv_obj_set_style_text_color(s, sub_color, 0);
  if (note) {
    lv_obj_t* n = lv_label_create(col);
    lv_label_set_text(n, note);
    lv_obj_set_width(n, lv_pct(100));
    lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(n, ui::font_small, 0);
    lv_obj_set_style_text_color(n, ui::color::text_faint, 0);
    lv_obj_set_style_pad_top(n, 6, 0);
  }
  return s;
}

static lv_obj_t* para(lv_obj_t* parent, const char* text, lv_color_t c, const lv_font_t* f) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

// ---------------------------------------------------------------- views

static std::string last_check_text() {
  uint32_t ago;
  int32_t last = settings::get_int("ota_last", 0);
  if (S.checked_ms) ago = (sys::millis() - S.checked_ms) / 1000;
  else if (last > 1700000000 && mesh_api::now() >= (uint32_t)last) ago = mesh_api::now() - last;
  else return "jamais vérifié";
  return "vérifié " + otam::fmt_ago(ago);
}

static void open_notes(lv_event_t*) { g_view = V_NOTES; render(); }
static void open_channel(lv_event_t*) { g_view = V_CHANNEL; render(); }
static void do_check(lv_event_t*) {
  check();
  if (S.err == CE_OFFLINE && !S.checking) ui::toast("Pas de Wi-Fi : connectez-vous dans Réglages.", ui::Toast::Warn);
  render();
}
static void do_restart(lv_event_t*) { ota::restart(); }
static void do_cancel(lv_event_t*) { ota::cancel(); }
static void do_dismiss(lv_event_t*) {
  S.installing = false;
  ota::clear();
  render();
}

static const char* check_error_text(char* buf, size_t n) {
  switch (S.err) {
    case CE_OFFLINE: return "Pas de Wi-Fi. Connectez-vous dans Réglages.";
    case CE_NETWORK: return "Le serveur ne répond pas. Réessayez dans un moment.";
    case CE_UNPUBLISHED: return "Aucune version n’est encore publiée sur ce canal.";
    case CE_SERVER: snprintf(buf, n, "Le serveur a répondu par une erreur (%d).", S.http); return buf;
    case CE_SIGNATURE: return "La version publiée n’a pas la signature BeMeshLink. Elle est ignorée.";
    default: return "La réponse du serveur est illisible.";
  }
}

// A row's detail line wraps freely; keep a preview to two lines.
static void clamp_detail(lv_obj_t* row, int lines) {
  lv_obj_t* mid = lv_obj_get_child(row, 1);   // [0] is the icon
  if (!mid || lv_obj_get_child_count(mid) < 2) return;
  lv_obj_t* d = lv_obj_get_child(mid, 1);
  lv_obj_set_height(d, lines * lv_font_get_line_height(ui::font_small));
}

static void build_main(lv_obj_t* root) {
  char sub[160], hint[64];
  ota::Progress p = ota::progress();
  lv_obj_t* pg = kit::page(root);
  const char* running = ota::running_version();
  bool online = net::state() == net::State::Online;

  if (S.unconfirmed) {
    uint32_t left = sys::millis() < ota::guard::CONFIRM_AFTER_MS ? (ota::guard::CONFIRM_AFTER_MS - sys::millis()) / 1000 + 1 : 0;
    snprintf(sub, sizeof sub, "BeMeshLink %s vérifie qu’il démarre bien. Encore %lu s.", running, (unsigned long)left);
    g_sub = status(pg, LV_SYMBOL_REFRESH, ui::color::info, "Finalisation", sub, ui::color::text_dim,
                   "Si quelque chose ne va pas, le T-Deck reviendra de lui-même à la version précédente.");
  } else if (p.phase == ota::Phase::Ready) {
    snprintf(sub, sizeof sub, "BeMeshLink %s est téléchargé et vérifié. Il s’installe au redémarrage.", S.m.version.c_str());
    status(pg, LV_SYMBOL_OK, ui::color::ok, "Prêt à installer", sub);
  } else if (S.checking) {
    snprintf(sub, sizeof sub, "Canal %s", channel_label());
    status(pg, LV_SYMBOL_REFRESH, ui::color::text_dim, "Recherche en cours…", sub);
  } else if (newer()) {
    char title[48];
    snprintf(title, sizeof title, "BeMeshLink %s", S.m.version.c_str());
    std::string date = otam::fmt_date(S.m.date);
    if (skipped(S.m)) snprintf(sub, sizeof sub, "Cette version n’a pas démarré sur votre T-Deck lors d’un premier essai.");
    else snprintf(sub, sizeof sub, "Nouvelle version · %s%s%s", otam::fmt_size(S.m.size).c_str(), date.empty() ? "" : " · ", date.c_str());
    status(pg, LV_SYMBOL_DOWNLOAD, ui::color::accent, title, sub, skipped(S.m) ? ui::color::warn : ui::color::text_dim);
  } else if (!online && (S.err == CE_OFFLINE || !S.have)) {
    status(pg, LV_SYMBOL_WIFI, ui::color::text_dim, "Pas de connexion", "Connectez le Wi-Fi dans Réglages pour rechercher les mises à jour.");
  } else if (S.err != CE_NONE && S.err != CE_UNPUBLISHED) {
    char buf[80];
    status(pg, LV_SYMBOL_WARNING, ui::color::warn, "Vérification impossible", check_error_text(buf, sizeof buf));
  } else {
    if (S.err == CE_UNPUBLISHED) snprintf(sub, sizeof sub, "Aucune version publiée sur le canal %s pour l’instant.", channel_label());
    else snprintf(sub, sizeof sub, "BeMeshLink %s · %s", running, last_check_text().c_str());
    lv_obj_t* l = status(pg, LV_SYMBOL_OK, ui::color::ok, "Votre T-Deck est à jour", sub);
    if (S.err == CE_NONE) g_sub = l;
  }

  bool available = !S.unconfirmed && p.phase != ota::Phase::Ready && !S.checking && newer();
  if (available) {
    lv_obj_t* r = ui::row(pg, nullptr, "Nouveautés", S.m.notes.c_str(), LV_SYMBOL_RIGHT, open_notes, nullptr);
    clamp_detail(r, 1);
  }
  ui::row(pg, nullptr, "Canal", nullptr, channel_label(), open_channel, nullptr);
  if (!available) {   // otherwise the action bar says it
    char ver[48];
    snprintf(ver, sizeof ver, "%s (%s)", running, sys::git_rev());
    kit::kv_row(pg, "Version installée", ver);
  }
  if (S.unconfirmed) return;   // nothing to do but wait

  // Action bar: the one thing to do now.
  hint[0] = 0;
  uint8_t pct = 100;
  bool power = !available || ota::power_ok(S.m.min_battery, &pct);
  if (available) {
    if (!power) snprintf(hint, sizeof hint, "Batterie %u %% : branchez le T-Deck", pct);
    else snprintf(hint, sizeof hint, "Vous avez %s", running);
  }
  lv_obj_t* bar = kit::action_bar(root, hint);
  if (!power) lv_obj_set_style_text_color(lv_obj_get_child(bar, 0), ui::color::warn, 0);
  lv_obj_t* primary;
  if (p.phase == ota::Phase::Ready) primary = ui::button(bar, "Redémarrer", true, do_restart, nullptr);
  else if (available) primary = ui::button(bar, "Installer", true, ask_install, nullptr);
  else if (S.checking) {
    primary = ui::button(bar, "Recherche…", false, nullptr, nullptr);
    lv_obj_add_state(primary, LV_STATE_DISABLED);
  } else {
    bool retry = S.err != CE_NONE && S.err != CE_UNPUBLISHED && S.err != CE_OFFLINE;
    primary = ui::button(bar, retry ? "Réessayer" : "Vérifier maintenant", true, do_check, nullptr);
  }
  ui::focus(primary);
}

static void build_job(lv_obj_t* root, const ota::Progress& p) {
  lv_obj_t* pg = kit::page(root);
  const char* v = S.m.version.c_str();
  char buf[160];
  if (p.phase == ota::Phase::Downloading || p.phase == ota::Phase::Verifying) {
    lv_obj_set_style_pad_top(pg, 16, 0);
    lv_obj_set_style_pad_row(pg, 4, 0);
    snprintf(buf, sizeof buf, p.phase == ota::Phase::Verifying ? "Vérification de BeMeshLink %s" : "Téléchargement de BeMeshLink %s", v);
    para(pg, buf, ui::color::text_dim, ui::font_body);
    g_pct = para(pg, "", ui::color::text, ui::font_display);
    g_bar = kit::progress(pg, 0);
    lv_obj_set_style_margin_top(g_bar, 4, 0);
    g_detail = para(pg, "", ui::color::text_faint, ui::font_small);
    lv_obj_set_style_margin_top(g_detail, 4, 0);
    lv_obj_t* bar = kit::action_bar(root, "Vous pouvez quitter cet écran.");
    if (p.phase == ota::Phase::Downloading) ui::focus(ui::button(bar, "Annuler", false, do_cancel, nullptr));
    tick(nullptr);
    return;
  }
  if (p.phase == ota::Phase::Ready) {
    snprintf(buf, sizeof buf, "BeMeshLink %s est téléchargé et sa signature vérifiée. Le redémarrage prend une dizaine de secondes.", v);
    status(pg, LV_SYMBOL_OK, ui::color::ok, "Prêt à installer", buf, ui::color::text_dim,
           "Si la nouvelle version ne démarre pas bien, le T-Deck revient de lui-même à la version actuelle.");
    lv_obj_t* bar = kit::action_bar(root, nullptr);
    ui::button(bar, "Plus tard", false, do_dismiss, nullptr);
    ui::focus(ui::button(bar, "Redémarrer", true, do_restart, nullptr));
    return;
  }
  // Failed
  snprintf(buf, sizeof buf, "Votre T-Deck garde la version %s.", ota::running_version());
  status(pg, LV_SYMBOL_WARNING, ui::color::danger, "Installation interrompue", error_text(p.error), ui::color::text_dim, buf);
  lv_obj_t* bar = kit::action_bar(root, nullptr);
  ui::button(bar, "Fermer", false, do_dismiss, nullptr);
  ui::focus(ui::button(bar, "Réessayer", true, [](lv_event_t*) { start_install(); }, nullptr));
}

// The trackball only moves focus. With the notes page and the button as the two focus stops, a move
// that would leave the page scrolls it instead while there is text left in that direction.
static lv_obj_t* g_notes;
static void notes_key_cb(lv_event_t* e) {
  if (!g_notes || lv_group_get_focused(ui::group()) == g_notes) return;
  lv_indev_t* in = lv_indev_active();
  uint32_t key = in ? lv_indev_get_key(in) : 0;
  int step = 3 * lv_font_get_line_height(ui::font_body);
  if (key == LV_KEY_NEXT && lv_obj_get_scroll_bottom(g_notes) > 0) lv_obj_scroll_by_bounded(g_notes, 0, -step, LV_ANIM_ON);
  else if (key == LV_KEY_PREV && lv_obj_get_scroll_top(g_notes) > 0) lv_obj_scroll_by_bounded(g_notes, 0, step, LV_ANIM_ON);
  else return;
  lv_group_focus_obj(g_notes);
  (void)e;
}

static void build_notes(lv_obj_t* root) {
  lv_obj_t* pg = kit::page(root);
  std::string meta = otam::fmt_date(S.m.date);
  meta = (meta.empty() ? "" : "Publiée le " + meta + " · ") + otam::fmt_size(S.m.size) + " · canal " + channel_label();
  para(pg, meta.c_str(), ui::color::text_faint, ui::font_small);
  // One paragraph per line of the notes, so lists keep their rhythm.
  size_t at = 0;
  while (at <= S.m.notes.size()) {
    size_t nl = S.m.notes.find('\n', at);
    std::string line = S.m.notes.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
    if (!line.empty()) para(pg, line.c_str(), ui::color::text, ui::font_body);
    if (nl == std::string::npos) break;
    at = nl + 1;
  }
  lv_obj_t* bar = kit::action_bar(root, nullptr);
  lv_obj_t* b = ui::button(bar, "Installer", true, ask_install, nullptr);
  lv_obj_update_layout(root);
  if (lv_obj_get_scroll_bottom(pg) <= 0) { ui::focus(b); return; }   // short notes: nothing to scroll
  // Long notes: the page is a focus stop of its own, shown by a yellow scrollbar.
  g_notes = pg;
  lv_obj_set_scrollbar_mode(pg, LV_SCROLLBAR_MODE_ON);
  lv_obj_set_style_width(pg, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(pg, 2, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(pg, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_ver(pg, 6, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(pg, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(pg, ui::color::line, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(pg, ui::color::accent, LV_PART_SCROLLBAR | LV_STATE_FOCUSED);
  lv_group_add_obj(ui::group(), pg);
  lv_group_remove_obj(b);   // page first, then the button
  lv_group_add_obj(ui::group(), b);
  lv_obj_add_event_cb(b, notes_key_cb, LV_EVENT_FOCUSED, nullptr);
  ui::focus(pg);
}

static void pick_channel(lv_event_t* e) {
  int beta = (int)(intptr_t)lv_event_get_user_data(e);
  if (beta != settings::get_int("ota_chan", 0)) {
    settings::set_int("ota_chan", beta);
    S.have = false;
    S.err = CE_NONE;
    S.checking = false;   // an answer for the old channel is dropped by seq
    check();
  }
  g_view = V_MAIN;
  render();
}

static void build_channel(lv_obj_t* root) {
  lv_obj_t* pg = kit::page(root);
  int beta = settings::get_int("ota_chan", 0);
  lv_obj_t* a = ui::row(pg, beta ? "" : LV_SYMBOL_OK, "Stable", "Versions éprouvées. Recommandé.", nullptr, pick_channel, (void*)0);
  lv_obj_t* b = ui::row(pg, beta ? LV_SYMBOL_OK : "", "Bêta", "Les nouveautés en avance, parfois avec des bugs.", nullptr,
                        pick_channel, (void*)1);
  para(pg, "En revenant à Stable, vous gardez la version installée jusqu’à la prochaine version stable.",
       ui::color::text_faint, ui::font_small);
  ui::focus(beta ? b : a);
}

static uint32_t signature() {
  ota::Progress p = ota::progress();
  bool job = S.installing || p.phase == ota::Phase::Downloading || p.phase == ota::Phase::Verifying;
  return (uint32_t)g_view | (uint32_t)job << 4 | (uint32_t)p.phase << 5 | (uint32_t)S.checking << 8 | (uint32_t)S.err << 9 |
         (uint32_t)S.have << 13 | (uint32_t)S.unconfirmed << 14 | (uint32_t)(net::state() == net::State::Online) << 15 |
         (uint32_t)(S.m.build & 0xFFFF) << 16;
}

static void render() {
  if (!g_root) return;
  lv_obj_clean(g_root);
  g_pct = g_bar = g_detail = g_sub = g_notes = nullptr;
  g_sig = signature();
  ota::Progress p = ota::progress();
  bool job = S.installing || p.phase == ota::Phase::Downloading || p.phase == ota::Phase::Verifying;
  if (g_view == V_NOTES && S.have) {
    char t[48];
    snprintf(t, sizeof t, "Nouveautés de %s", S.m.version.c_str());
    ui::header(g_root, t);
    build_notes(g_root);
  } else if (g_view == V_CHANNEL) {
    ui::header(g_root, "Canal de mises à jour");
    build_channel(g_root);
  } else if (job) {
    g_view = V_MAIN;
    ui::header(g_root, "Mise à jour");
    build_job(g_root, p);
  } else {
    g_view = V_MAIN;
    ui::header(g_root, "Mise à jour");
    build_main(g_root);
  }
}

// Live parts, 4 times a second while the screen is open.
static void tick(lv_timer_t*) {
  if (!g_root) return;
  if (signature() != g_sig) { render(); return; }
  ota::Progress p = ota::progress();
  if (g_pct && p.total) {
    uint32_t permille = (uint32_t)((uint64_t)p.done * 1000 / p.total);
    char buf[96];
    snprintf(buf, sizeof buf, "%lu %%", (unsigned long)(permille / 10));
    lv_label_set_text(g_pct, buf);
    lv_bar_set_value(g_bar, p.phase == ota::Phase::Verifying ? 1000 : permille, LV_ANIM_OFF);
    if (p.phase == ota::Phase::Verifying) snprintf(buf, sizeof buf, "Contrôle de l’empreinte et de la signature…");
    else {
      std::string eta = otam::fmt_eta(p.done, p.total, sys::millis() - S.started_ms);
      snprintf(buf, sizeof buf, "%s sur %s%s%s", otam::fmt_size(p.done).c_str(), otam::fmt_size(p.total).c_str(),
               eta.empty() ? "" : " · ", eta.c_str());
    }
    lv_label_set_text(g_detail, buf);
  }
  if (g_sub && S.unconfirmed) {
    uint32_t now = sys::millis();
    uint32_t left = now < ota::guard::CONFIRM_AFTER_MS ? (ota::guard::CONFIRM_AFTER_MS - now) / 1000 + 1 : 0;
    char sub[128];
    snprintf(sub, sizeof sub, "BeMeshLink %s vérifie qu’il démarre bien. Encore %lu s.", ota::running_version(), (unsigned long)left);
    lv_label_set_text(g_sub, sub);
  }
}

// ---------------------------------------------------------------- app lifecycle

static void create(lv_obj_t* root) {
  g_root = root;
  g_view = V_MAIN;
  render();
  g_timer = lv_timer_create(tick, 250, nullptr);
  // First visit with nothing known: look now rather than show an empty screen.
  if ((!S.have || S.err == CE_OFFLINE) && !S.checking && net::state() == net::State::Online) {
    check();
    render();
  }
}

static void destroy() {
  if (g_timer) lv_timer_delete(g_timer);
  g_timer = nullptr;
  g_root = nullptr;
  g_pct = g_bar = g_detail = g_sub = g_notes = nullptr;
}

static bool on_back() {
  if (g_view != V_MAIN) { g_view = V_MAIN; render(); return true; }
  ota::Progress p = ota::progress();
  if (S.installing && (p.phase == ota::Phase::Failed || p.phase == ota::Phase::Ready)) {
    S.installing = false;   // "Plus tard" / "Fermer"; a ready update stays one tap away on the main screen
    ota::clear();
    render();
    return true;
  }
  return false;
}

static void boot() {
  ota::begin();
  S.unconfirmed = ota::unconfirmed();
  char v[25] = "";
  if (ota::take_outcome(v, sizeof v) == ota::Outcome::RolledBack) {
    settings::set_str("ota_skip", v);   // do not offer it again; a newer version clears this naturally
    char t[96];
    snprintf(t, sizeof t, "BeMeshLink %s n’a pas pu démarrer. Retour à %s.", v, ota::running_version());
    ui::toast(t, ui::Toast::Warn);
  }
}

static void bg_loop() {
  uint32_t now = sys::millis();
  if (S.unconfirmed && now >= ota::guard::CONFIRM_AFTER_MS) {
    S.unconfirmed = false;
    ota::confirm();
    char v[25] = "", t[64];
    if (ota::take_outcome(v, sizeof v) == ota::Outcome::Installed) {
      snprintf(t, sizeof t, "BeMeshLink %s est installé.", v);
      ui::toast(t, ui::Toast::Ok);
    }
  }
  if (!S.checking && after(now, S.next_auto_ms) && net::state() == net::State::Online && !power::eco()) check();

  ota::Progress p = ota::progress();
  if (p.phase != S.last_phase) {
    S.last_phase = p.phase;
    update_badge();
    if (!g_root && p.phase == ota::Phase::Ready) ui::toast("Mise à jour prête : redémarrez pour l’installer.", ui::Toast::Ok);
    if (!g_root && p.phase == ota::Phase::Failed && p.error != ota::Error::Cancelled)
      ui::toast("La mise à jour a échoué. Votre version actuelle est intacte.", ui::Toast::Error);
    if (p.phase != ota::Phase::Downloading && p.phase != ota::Phase::Verifying) ui::set_activity("update", nullptr);
    if (p.phase == ota::Phase::Failed && p.error == ota::Error::Cancelled) {
      S.installing = false;
      ota::clear();
      ui::toast("Téléchargement annulé. Rien n’a changé.", ui::Toast::Info);
    }
  }
  if (p.phase == ota::Phase::Downloading && now - S.activity_ms > 500 && p.total) {
    S.activity_ms = now;
    char a[24];
    snprintf(a, sizeof a, LV_SYMBOL_DOWNLOAD " %lu %%", (unsigned long)((uint64_t)p.done * 100 / p.total));
    ui::set_activity("update", a);
  }
}

App app_update = {"update", "Mise à jour", LV_SYMBOL_DOWNLOAD, 0, create, destroy, on_back, boot, bg_loop, false};
