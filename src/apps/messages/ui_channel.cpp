// Conversation settings (notifications, region scope, path hash size, leave) and channel sharing.
#include "messages_ui.h"
#include "messages_mesh.h"
#include "msg_codec.h"
#include "core/mesh_api.h"
#include <stdio.h>
#include <string.h>

namespace msgapp {

static lv_obj_t* g_region_ta;

static void rebuild_keep_focus() {
  lv_obj_t* f = lv_group_get_focused(ui::group());
  lv_obj_t* parent = f ? lv_obj_get_parent(f) : nullptr;
  int idx = f && parent ? (int)lv_obj_get_index(f) : -1;
  int32_t y = parent ? lv_obj_get_scroll_y(parent) : 0;
  show(View::Settings);
  if (idx < 0) return;
  // the column is the first scrollable child after the header
  lv_obj_t* col = lv_obj_get_child(g_root, 1);
  lv_obj_t* again = col ? lv_obj_get_child(col, idx) : nullptr;
  if (again && lv_obj_get_group(again)) {
    lv_obj_scroll_to_y(col, y, LV_ANIM_OFF);
    lv_group_focus_obj(again);
  }
}

static void notify_cb(lv_event_t* e) {
  g_conv->notify = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  msgstore::dirty();
  update_badge();
  rebuild_keep_focus();
}

static void scope_cb(lv_event_t* e) {
  uint8_t mode = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  if (mode == msgstore::SCOPE_REGION) {
    lv_obj_t* body = sheet_open("Région de diffusion");
    g_region_ta = ui::textarea(body, "be-bru", true);
    lv_textarea_set_max_length(g_region_ta, 22);
    lv_textarea_set_text(g_region_ta, g_conv->scope);
    hint(body, "Nom de région MeshCore, sans #. Seuls les relais configurés pour cette région répéteront vos messages.");
    auto ok = [](lv_event_t*) {
      const char* t = lv_textarea_get_text(g_region_ta);
      while (*t == '#' || *t == ' ') t++;
      if (!*t) { ui::toast("Indiquez un nom de région", ui::Toast::Warn); return; }
      snprintf(g_conv->scope, sizeof g_conv->scope, "%s", t);
      g_conv->scope_mode = msgstore::SCOPE_REGION;
      msgstore::dirty();
      sheet_close();
      rebuild_keep_focus();
    };
    lv_obj_add_event_cb(g_region_ta, ok, LV_EVENT_READY, nullptr);
    lv_obj_t* r = lv_obj_create(body);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui::button(r, "Valider", true, ok, nullptr);
    sheet_finish(body, g_region_ta);
    return;
  }
  g_conv->scope_mode = mode;
  msgstore::dirty();
  rebuild_keep_focus();
}

static void hash_cb(lv_event_t* e) {
  msgmesh::set_path_hash_bytes((int)(intptr_t)lv_event_get_user_data(e));
  rebuild_keep_focus();
}

static void leave_cb(lv_event_t*) {
  char text[96];
  snprintf(text, sizeof text, "Vous ne recevrez plus %s et son historique sera effacé.", g_conv->name);
  ui::confirm("Quitter le canal ?", text, "Quitter", [](bool yes, void*) {
    if (!yes) return;
    leave(g_conv);
    g_conv = nullptr;
    g_from_arg = false;
    show(View::List);
  }, nullptr, true);
}

static void clear_cb(lv_event_t*) {
  ui::confirm("Effacer l’historique ?", "Les messages restent chez votre correspondant.", "Effacer", [](bool yes, void*) {
    if (!yes) return;
    msgstore::forget_history(g_conv);
    g_conv->preview[0] = 0;
    msgstore::dirty();
    show(View::Chat);
  }, nullptr, true);
}

static void reset_path_cb(lv_event_t*) {
  mesh_api::contact_reset_path(g_conv->key);
  ui::toast("Chemin oublié : le prochain message partira en inondation", ui::Toast::Ok);
  rebuild_keep_focus();
}

// Segmented 1 / 2 / 3 bytes control in one row.
static void hash_row(lv_obj_t* col) {
  int cur = msgmesh::path_hash_bytes();
  lv_obj_t* r = lv_obj_create(col);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(r, 6, 0);
  for (int b = 1; b <= 3; b++) {
    char t[16];
    snprintf(t, sizeof t, "%d octet%s", b, b > 1 ? "s" : "");
    lv_obj_t* btn = ui::button(r, t, b == cur, hash_cb, (void*)(intptr_t)b);
    lv_obj_set_flex_grow(btn, 1);
  }
}

void build_settings(lv_obj_t* root) {
  if (!g_conv) { show(View::List); return; }
  bool channel = g_conv->kind == msgstore::CH;
  ui::header(root, g_conv->name);
  lv_obj_t* col = screen_column(root);

  ui::section(col, "LISTE");
  lv_obj_t* first = ui::toggle(col, "Épingler en haut", g_conv->flags & msgstore::CF_PINNED, [](lv_event_t* e) {
    bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    g_conv->flags = on ? (g_conv->flags | msgstore::CF_PINNED) : (g_conv->flags & ~msgstore::CF_PINNED);
    msgstore::dirty();
    msgstore::flush(true);
  }, nullptr);
  mesh_api::Contact fav;
  if (!channel && mesh_api::contact_find(g_conv->key, 32, fav))
    ui::toggle(col, "Contact favori", fav.favourite, [](lv_event_t* e) {
      bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
      if (!mesh_api::contact_set_favourite(g_conv->key, on)) ui::toast("Impossible de modifier ce contact", ui::Toast::Error);
    }, nullptr);

  ui::section(col, "NOTIFICATIONS");
  choice_row(col, "Tous les messages", nullptr, g_conv->notify == msgstore::NOTIFY_ALL, notify_cb, (void*)(intptr_t)msgstore::NOTIFY_ALL);
  if (channel)   // in a direct conversation every message is addressed to us: same as "all"
    choice_row(col, "Mentions uniquement", nullptr, g_conv->notify == msgstore::NOTIFY_MENTIONS, notify_cb,
               (void*)(intptr_t)msgstore::NOTIFY_MENTIONS);
  choice_row(col, "Muet", "Ni alerte ni pastille, les messages restent ici", g_conv->notify == msgstore::NOTIFY_MUTE,
             notify_cb, (void*)(intptr_t)msgstore::NOTIFY_MUTE);

  if (channel) {
    char def[32], detail[64];
    msgmesh::default_scope(def, sizeof def);
    ui::section(col, "PORTÉE DES MESSAGES");
    snprintf(detail, sizeof detail, def[0] ? "Région du nœud : #%s" : "Le nœud n’en définit aucune", def);
    choice_row(col, "Réglage du nœud", detail, g_conv->scope_mode == msgstore::SCOPE_DEFAULT, scope_cb, (void*)(intptr_t)msgstore::SCOPE_DEFAULT);
    choice_row(col, "Tout le réseau", "Aucune région : tous les relais répètent", g_conv->scope_mode == msgstore::SCOPE_NONE,
               scope_cb, (void*)(intptr_t)msgstore::SCOPE_NONE);
    bool region = g_conv->scope_mode == msgstore::SCOPE_REGION && g_conv->scope[0];
    snprintf(detail, sizeof detail, region ? "#%s" : "Limiter à une région", g_conv->scope);
    choice_row(col, "Une région", detail, region, scope_cb, (void*)(intptr_t)msgstore::SCOPE_REGION);

    if (g_conv->name[0] != '#') {
      ui::section(col, "PARTAGE");
      ui::row(col, LV_SYMBOL_EYE_OPEN, "Clé et QR code", "Pour inviter quelqu’un dans ce canal", nullptr, [](lv_event_t*) {
        snprintf(g_share_name, sizeof g_share_name, "%s", g_conv->name);
        g_share_slot = channel_slot(g_conv);
        show(View::ShareKey);
      }, nullptr);
    }
  } else {
    ui::section(col, "ACHEMINEMENT");
    char detail[48];
    mesh_api::Contact ct;
    bool known = mesh_api::contact_find(g_conv->key, 32, ct);
    if (!known) snprintf(detail, sizeof detail, "Contact absent du nœud");
    else if (ct.path_len < 0) snprintf(detail, sizeof detail, "Aucun chemin connu : envoi par inondation");
    else snprintf(detail, sizeof detail, "Chemin connu, %d saut%s", ct.path_len, ct.path_len > 1 ? "s" : "");
    ui::row(col, LV_SYMBOL_REFRESH, "Oublier le chemin", detail, nullptr, known && ct.path_len >= 0 ? reset_path_cb : nullptr, nullptr);
  }

  ui::section(col, "EMPREINTE DES RELAIS (TOUT LE NŒUD)");
  hash_row(col);
  hint(col, "Identifiant de chaque relais dans le chemin d’un paquet. Plus long : moins de collisions entre relais, paquets un peu plus lourds.");

  lv_obj_t* end = lv_obj_create(col);
  lv_obj_remove_style_all(end);
  lv_obj_set_size(end, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_top(end, 10, 0);
  lv_obj_t* danger = channel ? ui::button(end, "Quitter le canal", false, leave_cb, nullptr)
                             : ui::button(end, "Effacer l’historique", false, clear_cb, nullptr);
  lv_obj_set_style_text_color(lv_obj_get_child(danger, 0), ui::color::danger, 0);
  ui::focus(first);
}

// ---------------------------------------------------------------- share
void build_share_key(lv_obj_t* root) {
  ui::header(root, g_share_name);
  uint8_t secret[32];
  int len = 0;
  if (g_share_slot < 0 || !msgmesh::channel_secret((uint8_t)g_share_slot, secret, len)) {
    ui::empty_state(screen_column(root), LV_SYMBOL_WARNING, "Clé introuvable", "Ce canal n’existe plus sur le nœud.");
    return;
  }
  lv_obj_t* body = lv_obj_create(root);
  lv_obj_remove_style_all(body);
  lv_obj_set_width(body, lv_pct(100));
  lv_obj_set_flex_grow(body, 1);
  lv_obj_set_style_pad_all(body, 10, 0);
  lv_obj_set_style_pad_column(body, 12, 0);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);

  char link[160];
  msg::channel_link(link, sizeof link, g_share_name, secret, len);
  lv_obj_t* frame = lv_obj_create(body);   // quiet zone: QR codes need a light margin to scan
  lv_obj_remove_style_all(frame);
  lv_obj_set_size(frame, 136, 136);
  lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(frame, ui::color::paper, 0);
  lv_obj_set_style_radius(frame, 8, 0);
  lv_obj_t* qr = lv_qrcode_create(frame);
  lv_qrcode_set_size(qr, 124);
  lv_qrcode_set_dark_color(qr, lv_color_black());
  lv_qrcode_set_light_color(qr, ui::color::paper);
  lv_qrcode_update(qr, link, strlen(link));
  lv_obj_center(qr);

  lv_obj_t* side = lv_obj_create(body);
  lv_obj_remove_style_all(side);
  lv_obj_set_flex_grow(side, 1);
  lv_obj_set_height(side, lv_pct(100));
  lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(side, 4, 0);
  lv_obj_t* t = lv_label_create(side);
  lv_label_set_text(t, "Scannez avec l’app MeshCore");
  lv_obj_set_width(t, lv_pct(100));
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_t* cap = lv_label_create(side);
  lv_label_set_text(cap, "ou saisissez la clé :");
  lv_obj_set_style_text_font(cap, ui::font_small, 0);
  lv_obj_set_style_text_color(cap, ui::color::text_dim, 0);
  char b64[64];
  msg::base64_encode(secret, (size_t)len, b64, sizeof b64);
  lv_obj_t* k = lv_label_create(side);
  lv_label_set_text(k, b64);
  lv_obj_set_width(k, lv_pct(100));
  lv_label_set_long_mode(k, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(k, ui::font_mono, 0);
  lv_obj_set_style_text_color(k, ui::color::accent, 0);
  lv_obj_set_style_text_line_space(k, 3, 0);
  lv_obj_t* warn = lv_label_create(side);
  lv_label_set_text(warn, "Qui a la clé lit tout le canal.");
  lv_obj_set_width(warn, lv_pct(100));
  lv_label_set_long_mode(warn, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_font(warn, ui::font_small, 0);
  lv_obj_set_style_text_color(warn, ui::color::text_faint, 0);
  lv_obj_t* spacer = lv_obj_create(side);
  lv_obj_remove_style_all(spacer);
  lv_obj_set_flex_grow(spacer, 1);
  lv_obj_t* go = ui::button(side, "Ouvrir le canal", true, [](lv_event_t*) {
    Conv* c = msgstore::find_channel(g_share_name);
    if (c) open_chat(c);
  }, nullptr);
  ui::focus(go);
}
}  // namespace msgapp
