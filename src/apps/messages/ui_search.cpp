// Search: conversations and contacts by name while typing, message text on Enter.
#include "messages_ui.h"
#include "msg_codec.h"
#include "core/mesh_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace msgapp {

uint32_t g_jump_id;
static char g_query[48];
static lv_obj_t *g_ta, *g_results;

// What a result row opens. Rows point into this table (rebuilt with the results).
struct Hit { Conv* conv; uint32_t id; uint8_t key[32]; };   // conv null: a contact without conversation yet
static constexpr int MAX_NAMES = 8, MAX_MSGS = 30;
static Hit g_hits[MAX_NAMES * 2 + MAX_MSGS];
static int g_nhits;

static void hit_cb(lv_event_t* e) {
  Hit& h = g_hits[(int)(intptr_t)lv_event_get_user_data(e)];
  Conv* c = h.conv;
  if (!c) {
    mesh_api::Contact ct;
    if (!mesh_api::contact_find(h.key, 32, ct)) return;
    c = msgstore::add_dm(ct.pub_key, ct.name);
  }
  g_jump_id = h.id;
  open_chat(c);
}

static lv_obj_t* hit_row(const char* icon, const char* title, const char* detail, Hit h) {
  if (g_nhits >= (int)(sizeof g_hits / sizeof g_hits[0])) return nullptr;
  g_hits[g_nhits] = h;
  return ui::row(g_results, icon, title, detail, nullptr, hit_cb, (void*)(intptr_t)g_nhits++);
}

static bool usable(Conv* c) { return c->kind != msgstore::CH || channel_slot(c) >= 0; }

// Names first (cheap, while typing); with_messages also scans every history (on Enter).
static void run(bool with_messages) {
  lv_obj_clean(g_results);
  g_nhits = 0;
  snprintf(g_query, sizeof g_query, "%s", lv_textarea_get_text(g_ta));
  if (!g_query[0]) { hint(g_results, "Tapez un nom de canal ou de contact. Entrée cherche aussi dans les messages."); return; }

  int order[msgstore::MAX_CONVS];
  int n = msgstore::sorted(order, msgstore::MAX_CONVS);
  int shown = 0;
  for (int i = 0; i < n && shown < MAX_NAMES; i++) {
    Conv* c = msgstore::at(order[i]);
    if (!usable(c) || !msg::fold_contains(c->name, g_query)) continue;
    hit_row(c->kind == msgstore::CH ? "#" : LV_SYMBOL_ENVELOPE, c->name, c->preview[0] ? c->preview : nullptr, {c, 0, {}});
    shown++;
  }
  mesh_api::Contact ct;
  shown = 0;
  for (int i = 0; mesh_api::contact_at(i, ct) && shown < MAX_NAMES; i++) {
    if (ct.type != mesh_api::TYPE_CHAT || !msg::fold_contains(ct.name, g_query) || msgstore::find_dm(ct.pub_key)) continue;
    Hit h{};
    memcpy(h.key, ct.pub_key, 32);
    hit_row(ui::icon::USER, ct.name, "Contact : écrire un message", h);
    shown++;
  }

  if (!with_messages) {
    if (!g_nhits) hint(g_results, "Aucun nom ne correspond. Entrée cherche dans les messages.");
    return;
  }
  Msg* buf = (Msg*)malloc(sizeof(Msg) * msgstore::KEEP);
  if (!buf) return;
  int found = 0;
  ui::section(g_results, "MESSAGES");
  for (int i = 0; i < n && found < MAX_MSGS; i++) {
    Conv* c = msgstore::at(order[i]);
    if (!usable(c)) continue;
    int m = msgstore::load(c, buf, msgstore::KEEP);
    for (int k = m - 1; k >= 0 && found < MAX_MSGS; k--) {   // newest first
      if (!msg::fold_contains(buf[k].text, g_query)) continue;
      char title[72], t[8];
      format_clock(buf[k].ts, t, sizeof t);
      char day[32];
      format_day(buf[k].ts, day, sizeof day);
      bool own = buf[k].flags & msgstore::F_OUT;
      snprintf(title, sizeof title, "%s · %s · %s %s", c->name, own ? "Vous" : buf[k].sender[0] ? buf[k].sender : c->name, day, t);
      lv_obj_t* r = hit_row(c->kind == msgstore::CH ? "#" : LV_SYMBOL_ENVELOPE, buf[k].text, title, {c, buf[k].id, {}});
      (void)r;
      found++;
    }
  }
  free(buf);
  if (!found) hint(g_results, "Aucun message ne contient ce texte.");
  else if (found == MAX_MSGS) hint(g_results, "Les 30 messages les plus récents sont affichés.");
}

void build_search(lv_obj_t* root) {
  g_jump_id = 0;
  ui::header(root, "Rechercher");
  lv_obj_t* col = screen_column(root);
  g_ta = ui::textarea(col, "Canal, contact ou mot…", true);
  lv_textarea_set_max_length(g_ta, sizeof g_query - 1);
  lv_textarea_set_text(g_ta, g_query);
  g_results = lv_obj_create(col);
  lv_obj_remove_style_all(g_results);
  lv_obj_set_size(g_results, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(g_results, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(g_results, 4, 0);
  lv_obj_add_event_cb(g_ta, [](lv_event_t*) { run(false); }, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(g_ta, [](lv_event_t*) { run(true); }, LV_EVENT_READY, nullptr);
  run(g_query[0] != 0);
  ui::focus(g_ta);
}
}  // namespace msgapp
