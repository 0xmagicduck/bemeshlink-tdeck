// Merle: chat with the assistant of bemeshlink.app. The question goes with the last three exchanges and,
// unless removed, my province or the repeater asked about; never my position or keys. A notice says so
// before the first question. The conversation lives in RAM (PSRAM) until the reboot.
#include "ui/ui.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/settings.h"
#include "merle_core.h"
#include "../network/shared.h"
#include <stdio.h>
#include <string.h>

using namespace merle;

static constexpr int KEEP = 6;   // turns on screen and in memory

static std::vector<Turn> g_turns;
static Sse g_sse;
static uint32_t g_gen;                     // the stream whose answer we still want
static std::string g_relay, g_relay_name;  // asked from a repeater card
static bool g_no_context;
static lv_obj_t* g_root;
static lv_obj_t* g_answer;                 // label of the last turn's answer
static lv_obj_t* g_status;                 // label of the "Merle réfléchit…" line
static lv_obj_t* g_page;                   // the reader
static lv_obj_t* g_input;                  // the question field
static std::string g_shown_area;           // the province the header announces, the only one sent
static lv_timer_t* g_timer;
static bool g_dirty;
static int g_qr = -1;                      // source shown as a QR code, -2 = the site, -1 = none

static void render();

static const char* name_of(uint32_t id) {
  if (const netdata::DirEntry* e = network_data::lookup(id)) return e->name;
  uint8_t key[4] = {(uint8_t)(id >> 24), (uint8_t)(id >> 16), (uint8_t)(id >> 8), (uint8_t)id};
  static mesh_api::Contact c;
  static char name[33];
  if (!mesh_api::contact_find(key, 4, c)) return nullptr;
  snprintf(name, sizeof name, "%.32s", c.name);
  netdata::clean_name(name);
  return name[0] ? name : nullptr;
}

static std::string area() { return g_no_context ? "" : network_data::home_area(); }

// ---------------------------------------------------------------- the stream
static void on_data(const char* data, size_t n, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_gen || g_turns.empty()) return;
  Turn& t = g_turns.back();
  Turn::State before = t.state;
  std::string tool = t.tool;
  g_sse.feed(data, n, t);
  if (t.state != before && !t.running()) render();
  else g_dirty = true;   // drawn by the timer: a relayout per network chunk would stall the mesh
}

static void on_done(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_gen || g_turns.empty()) return;
  Turn& t = g_turns.back();
  if (!t.running()) return;
  char code[24] = "network";
  if (r.status == 405) snprintf(code, sizeof code, "off");
  else if (r.status > 0 && r.status != 200) {
    const char* at = strstr(r.body.c_str(), "\"code\":");
    if (at) sscanf(at + 7, " \"%23[a-z_]", code);
    else snprintf(code, sizeof code, "unavailable");
  }
  t.code = code;
  t.state = Turn::Error;
  if (g_root) render();
  else ui::toast(error_fr(t.code, r.status), ui::Toast::Warn);
}

static bool ask(const std::string& question) {
  if (net::state() != net::State::Online) { ui::toast("Pas de Wi-Fi : Merle a besoin d’Internet", ui::Toast::Warn); return false; }
  // a repeater or my province, as the header says
  std::string body = request_body(question, g_turns, g_relay, g_relay.empty() ? g_shown_area : "");
  char u[128];
  snprintf(u, sizeof u, "%s/api/v1/ask", net::api_base());
  if (!net::stream(u, body, on_data, on_done, (void*)(uintptr_t)++g_gen)) {
    ui::toast("Une réponse se termine, réessayez dans un instant", ui::Toast::Warn);
    return false;
  }
  if (g_turns.size() >= KEEP) g_turns.erase(g_turns.begin());
  Turn t;
  t.question = question;
  g_turns.push_back(t);
  g_sse.buf.clear();
  render();
  return true;
}

static void stop() {
  if (g_turns.empty() || !g_turns.back().running()) return;
  g_gen++;
  net::stream_cancel();
  g_turns.back().state = Turn::Stopped;
}

// ---------------------------------------------------------------- widgets
static lv_obj_t* text(lv_obj_t* parent, const char* s, const lv_font_t* font, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, c, 0);
  lv_obj_set_style_text_line_space(l, 2, 0);
  return l;
}

// ---------------------------------------------------------------- actions
static void consent_cb(lv_event_t*) { settings::set_int("merle_ok", 1); render(); }
static void stop_cb(lv_event_t*) { stop(); render(); }
static void retry_cb(lv_event_t*) {   // the user's choice only: every question costs
  if (g_turns.empty()) return;
  Turn old = g_turns.back();
  g_turns.pop_back();
  if (!ask(old.question)) g_turns.push_back(old);   // not sent: the question stays
}
static void suggest_cb(lv_event_t* e) { ask((const char*)lv_event_get_user_data(e)); }
static bool send_cb(const char* s, void*) {
  if (!*s) return false;
  if (net::state() != net::State::Online) { ask(s); return false; }   // ask() says why; keep what was typed
  // the Enter still held must not click « Arrêter », which the next screen focuses
  if (lv_indev_t* in = lv_indev_active()) lv_indev_wait_release(in);
  lv_async_call([](void* p) {   // ask() rebuilds the composer
    std::string* q = (std::string*)p;
    // refused (the last answer is still winding down): the question goes back in the field
    if (!ask(*q) && g_input) lv_textarea_set_text(g_input, q->c_str());
    delete q;
  }, new std::string(s));
  return true;
}

enum { M_RETRY, M_HUMAN, M_CONTEXT, M_CLEAR, M_SOURCE, M_RELAY = 32 };   // M_SOURCE + n, M_RELAY + n: source n
static int g_menu[12];
static std::string g_menu_label[12];

static void menu_picked(int i, void*) {
  if (i < 0) return;
  int what = g_menu[i];
  if (what == M_RETRY) { retry_cb(nullptr); return; }
  if (what == M_CLEAR) { stop(); g_turns.clear(); g_relay.clear(); }
  else if (what == M_CONTEXT) { g_no_context = true; g_relay.clear(); ui::toast("Contexte retiré", ui::Toast::Ok); }
  else if (what == M_HUMAN) g_qr = -2;
  else if (what >= M_RELAY) {
    // the card needs the whole key: the source picked cites it
    const std::vector<Source>& src = g_turns.back().sources;
    if (what - M_RELAY < (int)src.size()) {
      std::string arg = "rep:" + src[what - M_RELAY].href.substr(6);
      ui::open("network", arg.c_str());
    }
    return;
  } else g_qr = what - M_SOURCE;
  render();
}

static void more_cb(lv_event_t*) {
  static ui::MenuItem items[12];
  int n = 0;
  auto add = [&](int what, const char* icon, const std::string& label, bool danger = false) {
    if (n == 12) return;
    g_menu[n] = what;
    g_menu_label[n] = label;
    items[n] = {icon, g_menu_label[n].c_str(), danger};
    n++;
  };
  if (!g_turns.empty()) {
    const Turn& t = g_turns.back();
    if (t.state == Turn::Stopped || (t.state == Turn::Error && can_retry(t.code))) add(M_RETRY, LV_SYMBOL_REFRESH, "Réessayer");
    for (const Action& a : t.actions)
      for (size_t i = 0; i < t.sources.size(); i++) {
        const Source& s = t.sources[i];
        if (a.what == "relay" && s.href.size() == 6 + 64 && s.href.rfind("#node=" + a.ref, 0) == 0)
          add(M_RELAY + (int)i, ui::icon::SIGNAL, "Fiche de " + source_label(s));
      }
    for (size_t i = 0; i < t.sources.size(); i++)
      if (!source_url(net::api_base(), t.sources[i].href).empty()) add(M_SOURCE + (int)i, ui::icon::QR, source_label(t.sources[i]));
    if (t.handoff) add(M_HUMAN, ui::icon::QUESTION, "Écrire à une personne");
  }
  if (!area().empty() || !g_relay.empty()) add(M_CONTEXT, LV_SYMBOL_EYE_CLOSE, "Retirer le contexte");
  if (!g_turns.empty()) add(M_CLEAR, LV_SYMBOL_TRASH, "Effacer la conversation", true);
  if (!n) { ui::toast("Posez d’abord une question", ui::Toast::Info); return; }
  ui::menu("Merle", items, n, menu_picked, nullptr);
}

// ---------------------------------------------------------------- screens
static void build_consent(lv_obj_t* root) {
  lv_obj_t* p = ui::page(root);
  text(p, "Vos questions quittent l’appareil", ui::font_body_strong, ui::color::text);
  text(p, "Merle est une IA. Votre question et les derniers échanges sont envoyés à bemeshlink.app, qui les "
          "transmet à Anthropic avec des données publiques du réseau. Aussi, selon le cas : votre province ou le "
          "répéteur consulté. Jamais votre position ni vos clés. N’écrivez pas de données personnelles.",
       ui::font_small, ui::color::text_dim);
  ui::focus(ui::button(p, "J’ai compris", true, consent_cb, nullptr));
}

static std::string status_line() { return std::string(tool_fr(g_turns.back().tool)) + "…"; }

static void build_turn(const Turn& t, bool last) {
  lv_obj_t* q = text(g_page, t.question.c_str(), ui::font_body_strong, ui::color::text);
  lv_obj_set_style_pad_all(q, 6, 0);
  lv_obj_set_style_radius(q, 8, 0);
  lv_obj_set_style_bg_opa(q, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(q, ui::color::surface, 0);
  std::string a = readable(t.answer, name_of);
  lv_obj_t* l = text(g_page, a.c_str(), ui::font_body, ui::color::text);
  if (a.empty()) lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
  if (last) g_answer = l;
  if (t.state == Turn::Error) text(g_page, error_fr(t.code, t.code == "off" ? 405 : t.code == "network" ? -1 : 503), ui::font_small, ui::color::warn);
  if (t.state == Turn::Stopped) text(g_page, "Arrêté.", ui::font_small, ui::color::text_faint);
  if (t.cut) text(g_page, "Réponse coupée : demandez-en une partie.", ui::font_small, ui::color::text_faint);
  if (last && t.state == Turn::Done && (!t.sources.empty() || t.handoff))
    text(g_page, "Liens et actions dans le menu à droite de la saisie.", ui::font_small, ui::color::text_faint);
}

static void build_suggestions(lv_obj_t* root) {
  lv_obj_t* col = ui::column(root);
  static const char* const ABOUT_RELAY[] = {"Comment va ce répéteur ?", "Qui dépend de ce répéteur ?"};
  static const char* const GENERAL[] = {"Le réseau fonctionne-t-il bien ?", "Quelles pannes importantes en ce moment ?",
                                        "Comment va le réseau dans ma province ?", "Quels réglages radio pour rejoindre ?",
                                        "Personne n’entend mon node : que vérifier ?"};
  if (!g_relay.empty()) {
    std::string s = "À PROPOS DE " + g_relay_name;
    ui::section(col, s.c_str());
    for (const char* q : ABOUT_RELAY) ui::row(col, ui::icon::QUESTION, q, nullptr, nullptr, suggest_cb, (void*)q);
  } else {
    ui::section(col, "DEMANDEZ PAR EXEMPLE");
    for (const char* q : GENERAL) {
      if (area().empty() && strstr(q, "ma province")) continue;
      ui::row(col, ui::icon::QUESTION, q, nullptr, nullptr, suggest_cb, (void*)q);
    }
  }
}

static void build_chat(lv_obj_t* root) {
  bool running = !g_turns.empty() && g_turns.back().running();
  if (g_turns.empty()) build_suggestions(root);
  else {
    g_page = ui::reader(root);
    for (size_t i = 0; i < g_turns.size(); i++) build_turn(g_turns[i], i + 1 == g_turns.size());
  }
  if (running) {
    lv_obj_t* bar = ui::action_bar(root);
    ui::spinner(bar, 18);
    g_status = lv_label_create(bar);
    lv_label_set_long_mode(g_status, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(g_status, 1);
    lv_obj_set_height(g_status, lv_font_get_line_height(ui::font_small));
    lv_obj_set_style_text_font(g_status, ui::font_small, 0);
    lv_obj_set_style_text_color(g_status, ui::color::text_dim, 0);
    lv_label_set_text(g_status, status_line().c_str());
    ui::focus(ui::button(bar, "Arrêter", false, stop_cb, nullptr));
    return;
  }
  lv_obj_t* ta = ui::composer(root, "Votre question", 2, MAX_QUESTION, send_cb, nullptr);
  ui::icon_button(lv_obj_get_parent(ta), ui::icon::MORE_V, more_cb, nullptr);
  g_input = ta;
  lv_group_focus_obj(ta);
}

static void build_qr(lv_obj_t* root) {
  std::string url = net::api_base(), title = "Écrire à une personne";
  if (g_qr >= 0 && !g_turns.empty() && g_qr < (int)g_turns.back().sources.size()) {
    const Source& s = g_turns.back().sources[g_qr];
    url = source_url(net::api_base(), s.href);
    title = source_label(s);
  }
  lv_obj_t* col = ui::column(root);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, 2, 0);
  lv_obj_t* l = text(col, title.c_str(), ui::font_small, ui::color::text_dim);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_height(l, lv_font_get_line_height(ui::font_small));
  ui::qr(col, url.c_str(), 160);
}

static void render() {
  if (!g_root) return;
  lv_group_remove_all_objs(ui::group());
  lv_obj_clean(g_root);
  g_answer = g_status = g_page = g_input = nullptr;
  g_dirty = false;
  // the header says what goes with the question
  std::string about = "assistant IA";
  g_shown_area = area();
  if (!g_relay.empty()) about = "IA · " + g_relay_name;
  else if (!g_shown_area.empty()) about = std::string("IA · ") + netdata::area_name(g_shown_area.c_str());
  about.push_back(0);
  netdata::cut_utf8(&about[0], 30);
  ui::header(g_root, "Merle", about.c_str());
  if (!settings::get_int("merle_ok", 0)) build_consent(g_root);
  else if (g_qr != -1) build_qr(g_root);
  else build_chat(g_root);
  if (g_page) {   // the end of the conversation; a long finished answer is read from its start
    lv_obj_update_layout(g_page);
    lv_obj_scroll_to_y(g_page, LV_COORD_MAX, LV_ANIM_OFF);
    if (g_answer && g_turns.back().state == Turn::Done && lv_obj_get_height(g_answer) > lv_obj_get_height(g_page) - 40)
      lv_obj_scroll_to_view(lv_obj_get_child(g_page, lv_obj_get_index(g_answer) - 1), LV_ANIM_OFF);
  }
}

static void tick(lv_timer_t*) {
  if (!g_dirty || !g_answer || g_turns.empty()) return;
  g_dirty = false;
  const Turn& t = g_turns.back();
  std::string a = readable(t.answer, name_of);
  lv_label_set_text(g_answer, a.c_str());
  if (a.empty()) lv_obj_add_flag(g_answer, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_remove_flag(g_answer, LV_OBJ_FLAG_HIDDEN);
  if (g_status) lv_label_set_text(g_status, t.state == Turn::Writing ? "Merle écrit…" : status_line().c_str());
  lv_obj_update_layout(g_page);
  lv_obj_scroll_to_y(g_page, LV_COORD_MAX, LV_ANIM_OFF);
}

static void create(lv_obj_t* root) {
  g_root = root;
  g_qr = -1;
  const char* arg = ui::open_arg();   // "relay:<64 hex>" from a repeater card
  if (!strncmp(arg, "relay:", 6) && netdata::key_id(arg + 6)) {
    g_relay = arg + 6;
    const char* name = name_of(netdata::key_id(arg + 6));
    g_relay_name = name ? name : "ce répéteur";
    if (!g_turns.empty() && !g_turns.back().running()) g_turns.clear();   // a new subject
  }
  render();
  g_timer = lv_timer_create(tick, 150, nullptr);
}

static void destroy() {
  g_root = g_answer = g_status = g_page = g_input = nullptr;
  if (g_timer) { lv_timer_delete(g_timer); g_timer = nullptr; }
}

static bool on_back() {
  if (g_qr == -1) return false;
  g_qr = -1;
  render();
  return true;
}

App app_merle = {"merle", "Merle", ui::icon::QUESTION, 0, create, destroy, on_back, nullptr, nullptr, false};
