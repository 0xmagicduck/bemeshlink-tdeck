// Conversation list, "new conversation" menu and the join / create / contact forms.
#include "messages_ui.h"
#include "messages_mesh.h"
#include "msg_codec.h"
#include "core/mesh_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace msgapp {

static lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  ui::paint_label(l, LV_OPA_COVER);
  return l;
}

// ---------------------------------------------------------------- list
static void row_cb(lv_event_t* e) { open_chat((Conv*)lv_event_get_user_data(e)); }

static lv_obj_t* conv_row(lv_obj_t* list, Conv* c) {
  bool channel = c->kind == msgstore::CH;
  bool unread = c->unread > 0 && c->notify != msgstore::NOTIFY_MUTE;
  lv_obj_t* r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), 44);
  lv_obj_set_style_pad_hor(r, 8, 0);
  lv_obj_set_style_radius(r, 6, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 8, 0);
  lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  avatar(r, c->name, channel, 30);

  lv_obj_t* mid = lv_obj_create(r);
  lv_obj_remove_style_all(mid);
  lv_obj_set_flex_grow(mid, 1);
  lv_obj_set_height(mid, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(mid, 1, 0);
  lv_obj_remove_flag(mid, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* name = label(mid, c->name, ui::font_body, ui::color::text);
  lv_obj_set_size(name, lv_pct(100), lv_font_get_line_height(ui::font_body));
  lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
  const char* pv = c->preview[0] ? c->preview : "Aucun message";
  char draft[80];
  if (const char* d = draft_of(c)) {
    snprintf(draft, sizeof draft, "Brouillon : %s", d);
    draft[msg::utf8_fit(draft, sizeof draft - 1)] = 0;
    for (char* p = draft; *p; p++) if (*p == '\n') *p = ' ';
    pv = draft;
  }
  lv_obj_t* prev = label(mid, pv, ui::font_small, unread || draft_of(c) ? ui::color::text : c->preview[0] ? ui::color::text_dim : ui::color::text_faint);
  lv_obj_set_size(prev, lv_pct(100), lv_font_get_line_height(ui::font_small));
  lv_label_set_long_mode(prev, LV_LABEL_LONG_DOT);

  lv_obj_t* right = lv_obj_create(r);
  lv_obj_remove_style_all(right);
  lv_obj_set_size(right, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_row(right, 3, 0);
  lv_obj_remove_flag(right, LV_OBJ_FLAG_CLICKABLE);
  char t[24] = "";
  if (c->last) format_ago(c->last, t, sizeof t);
  label(right, t, ui::font_small, unread ? ui::color::accent : ui::color::text_faint);
  if (c->notify == msgstore::NOTIFY_MUTE) {
    label(right, LV_SYMBOL_MUTE, ui::font_small, ui::color::text_faint);
  } else if (c->unread) {
    char n[12];
    if (c->unread_mentions) snprintf(n, sizeof n, "@ %u", c->unread > 99 ? 99 : c->unread);
    else snprintf(n, sizeof n, "%u", c->unread > 99 ? 99 : c->unread);
    pill(right, n, c->notify == msgstore::NOTIFY_ALL || c->unread_mentions);
  } else {   // the pin, or a space that keeps the time on the same baseline
    label(right, (c->flags & msgstore::CF_PINNED) ? ui::icon::PIN : " ", ui::font_small, ui::color::text_faint);
  }
  lv_obj_add_event_cb(r, row_cb, LV_EVENT_CLICKED, c);
  lv_obj_set_user_data(r, c);
  ui::solid_focus(r);
  lv_group_add_obj(ui::group(), r);
  return r;
}

static lv_obj_t* g_list;

// Favourite contacts (Nœuds > Favori, or a conversation's settings) as a strip of shortcuts.
// Rows keep the key, not the index: the phone app can remove a contact while the screen is up.
static uint8_t g_fav_keys[12][32];
static void open_dm(const uint8_t* key) {
  mesh_api::Contact ct;
  if (mesh_api::contact_find(key, 32, ct)) open_chat(msgstore::add_dm(ct.pub_key, ct.name));
  else ui::toast("Ce contact n’existe plus", ui::Toast::Warn);
}
static void fav_cb(lv_event_t* e) { open_dm((const uint8_t*)lv_event_get_user_data(e)); }

static void favourites(lv_obj_t* list) {
  lv_obj_t* strip = nullptr;
  mesh_api::Contact ct;
  int n = 0;
  for (int i = 0; mesh_api::contact_at(i, ct) && n < 12; i++) {
    if (!ct.favourite || ct.type != mesh_api::TYPE_CHAT) continue;
    if (!strip) {
      strip = lv_obj_create(list);
      lv_obj_remove_style_all(strip);
      lv_obj_set_size(strip, lv_pct(100), LV_SIZE_CONTENT);
      lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
      lv_obj_set_style_pad_column(strip, 6, 0);
      lv_obj_set_style_pad_ver(strip, 2, 0);
      lv_obj_set_scroll_dir(strip, LV_DIR_HOR);
      lv_obj_set_scrollbar_mode(strip, LV_SCROLLBAR_MODE_OFF);
    }
    lv_obj_t* b = lv_obj_create(strip);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 56, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(b, 3, 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(b, 2, 0);
    lv_obj_add_flag(b, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    avatar(b, ct.name, false, 28);
    lv_obj_t* l = label(b, ct.name, ui::font_small, ui::color::text_dim);
    lv_obj_set_size(l, 52, lv_font_get_line_height(ui::font_small));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    memcpy(g_fav_keys[n], ct.pub_key, 32);
    lv_obj_add_event_cb(b, fav_cb, LV_EVENT_CLICKED, g_fav_keys[n]);
    ui::solid_focus(b);
    lv_group_add_obj(ui::group(), b);
    n++;
  }
}

void build_list(lv_obj_t* root) {
  lv_obj_t* h = ui::header(root, "Messages");
  icon_button(h, ui::icon::SEARCH, [](lv_event_t*) { show(View::Search); }, nullptr);
  lv_obj_t* add = icon_button(h, LV_SYMBOL_PLUS, [](lv_event_t*) { g_conv = nullptr; show(View::NewMenu); }, nullptr);
  g_list = screen_column(root);
  favourites(g_list);
  int order[msgstore::MAX_CONVS];
  int n = msgstore::sorted(order, msgstore::MAX_CONVS);
  lv_obj_t* first = nullptr;
  lv_obj_t* focus = nullptr;
  for (int i = 0; i < n; i++) {
    Conv* c = msgstore::at(order[i]);
    if (c->kind == msgstore::CH && channel_slot(c) < 0) continue;   // channel left from the phone app
    lv_obj_t* r = conv_row(g_list, c);
    if (!first) first = r;
    if (c == g_conv) focus = r;
  }
  if (!first) {
    ui::empty_state(g_list, LV_SYMBOL_ENVELOPE, "Aucune conversation",
                    "Rejoignez un canal ou écrivez à un contact avec le bouton +.");
    ui::focus(add);
    return;
  }
  ui::focus(focus ? focus : first);
  if (focus) lv_obj_scroll_to_view(focus, LV_ANIM_OFF);
}

void list_refresh() {
  if (g_view != View::List || !g_root) return;
  lv_obj_t* f = lv_group_get_focused(ui::group());
  Conv* keep = f ? (Conv*)lv_obj_get_user_data(f) : nullptr;
  Conv* saved = g_conv;
  g_conv = keep;
  show(View::List);
  g_conv = saved;
}

// ---------------------------------------------------------------- new conversation
static void go(lv_event_t* e) { show((View)(intptr_t)lv_event_get_user_data(e)); }

static bool pasted_link(const char* text);
void build_new_menu(lv_obj_t* root) {
  ui::header(root, "Nouvelle conversation");
  lv_obj_t* col = screen_column(root);
  lv_obj_t* first = ui::row(col, "#", "Rejoindre un canal public", "Par son nom, par exemple #brussels", nullptr, go, (void*)(intptr_t)View::JoinHashtag);
  ui::row(col, LV_SYMBOL_DOWNLOAD, "Rejoindre un canal privé", "Avec la clé qu’on vous a partagée", nullptr, go, (void*)(intptr_t)View::JoinKey);
  ui::row(col, LV_SYMBOL_PLUS, "Créer un canal privé", "Une clé neuve, à partager par QR code", nullptr, go, (void*)(intptr_t)View::CreatePrivate);
  ui::row(col, LV_SYMBOL_ENVELOPE, "Message direct", "Écrire à un de vos contacts", nullptr, go, (void*)(intptr_t)View::Contacts);
  if (!strncasecmp(ui::clipboard(), "meshcore://", 11))
    ui::row(col, ui::icon::LINK, "Ouvrir le lien copié", ui::clipboard(), nullptr, [](lv_event_t*) { pasted_link(ui::clipboard()); }, nullptr);
  ui::focus(first);
}

// Shared form scaffolding: a column with fields, a hint and one primary button.
static lv_obj_t* g_f1;
static lv_obj_t* g_f2;

static lv_obj_t* field_label(lv_obj_t* col, const char* text) {
  lv_obj_t* l = label(col, text, ui::font_small, ui::color::text_dim);
  lv_obj_set_style_pad_left(l, 2, 0);
  lv_obj_set_style_pad_top(l, 2, 0);
  return l;
}

static lv_obj_t* submit_row(lv_obj_t* col, const char* text, lv_event_cb_t cb) {
  lv_obj_t* r = lv_obj_create(col);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_top(r, 4, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return ui::button(r, text, true, cb, nullptr);
}

static void enter_submits(lv_obj_t* ta, lv_event_cb_t cb) {
  lv_obj_add_event_cb(ta, cb, LV_EVENT_READY, nullptr);
}

static bool open_channel_named(const char* name) {
  mesh_api::Channel ch;
  for (int i = 0; mesh_api::channel_at(i, ch); i++) {
    if (!strcmp(ch.name, name)) { open_chat(msgstore::add_channel(name)); return true; }
  }
  return false;
}

bool join_link(const char* url) {
  msg::MeshLink ml;
  if (!msg::parse_mesh_link(url, ml)) { ui::toast("Lien MeshCore illisible", ui::Toast::Error); return false; }
  if (ml.channel) {
    mesh_api::Channel ch;
    for (int i = 0; mesh_api::channel_at(i, ch); i++) {
      if (strcmp(ch.name, ml.name)) continue;
      uint8_t have[32];
      int len = 0;
      if (msgmesh::channel_secret(ch.idx, have, len) && len == ml.key_len && !memcmp(have, ml.key, len)) break;
      ui::toast("Un canal de ce nom a une autre clé : quittez-le d’abord", ui::Toast::Error);
      return false;
    }
    if (open_channel_named(ml.name)) return true;
    char b64[64];
    msg::base64_encode(ml.key, (size_t)ml.key_len, b64, sizeof b64);
    if (!mesh_api::channel_add(ml.name, b64)) { ui::toast("Plus de place pour un canal", ui::Toast::Error); return false; }
    ui::toast("Canal rejoint", ui::Toast::Ok);
    return open_channel_named(ml.name);
  }
  mesh_api::Contact ct;
  if (!mesh_api::contact_find(ml.key, 32, ct)) {
    ct = mesh_api::Contact{};
    memcpy(ct.pub_key, ml.key, 32);
    memcpy(ct.name, ml.name, sizeof ct.name);
    ct.type = ml.type;
    if (!mesh_api::contact_add(ct)) { ui::toast("Carnet plein : contact non ajouté", ui::Toast::Error); return false; }
    ui::toast("Contact ajouté", ui::Toast::Ok);
  }
  if (ct.type == mesh_api::TYPE_CHAT) { open_chat(msgstore::add_dm(ct.pub_key, ct.name)); return true; }
  char arg[72] = "key:";
  for (int i = 0; i < 32; i++) snprintf(arg + 4 + 2 * i, 3, "%02x", ct.pub_key[i]);
  ui::open("nodes", arg);
  return true;
}

// A link pasted in a join form wins over the other fields. The text is copied: joining rebuilds the screen.
static bool pasted_link(const char* text) {
  while (*text == ' ') text++;
  if (strncasecmp(text, "meshcore://", 11)) return false;
  char url[msg::MAX_URL + 1];
  snprintf(url, sizeof url, "%s", text);
  join_link(url);
  return true;
}

static void join_hashtag_cb(lv_event_t*) {
  if (pasted_link(lv_textarea_get_text(g_f1))) return;
  char name[32];
  msg::hashtag_name(lv_textarea_get_text(g_f1), name, sizeof name);
  if (strlen(name) < 2) { ui::toast("Donnez un nom au canal", ui::Toast::Warn); return; }
  if (open_channel_named(name)) return;   // already joined
  if (!mesh_api::channel_add(name, nullptr)) { ui::toast("Plus de place pour un canal", ui::Toast::Error); return; }
  ui::toast("Canal rejoint", ui::Toast::Ok);
  open_channel_named(name);
}

void build_join_hashtag(lv_obj_t* root) {
  ui::header(root, "Canal public");
  lv_obj_t* col = screen_column(root);
  field_label(col, "Nom du canal");
  g_f1 = ui::textarea(col, "#brussels", true);
  lv_textarea_set_max_length(g_f1, msg::MAX_URL);   // room for a pasted meshcore:// link
  enter_submits(g_f1, join_hashtag_cb);
  g_f2 = hint(col, "");
  // what will be joined, as the name is normalised (lower case, dashes)
  auto preview = [](lv_event_t*) {
    char name[32];
    msg::hashtag_name(lv_textarea_get_text(g_f1), name, sizeof name);
    char t[128];
    if (strlen(name) < 2) snprintf(t, sizeof t, "La clé découle du nom : quiconque connaît le nom lit et écrit ce canal.");
    else snprintf(t, sizeof t, "Vous rejoindrez %s. Quiconque connaît ce nom lit et écrit ce canal.", name);
    lv_label_set_text(g_f2, t);
  };
  lv_obj_add_event_cb(g_f1, preview, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_send_event(g_f1, LV_EVENT_VALUE_CHANGED, nullptr);
  submit_row(col, "Rejoindre", join_hashtag_cb);
  ui::focus(g_f1);
}

static void join_key_cb(lv_event_t*) {
  const char* name = lv_textarea_get_text(g_f1);
  char b64[64];
  if (pasted_link(name) || pasted_link(lv_textarea_get_text(g_f2))) return;
  if (!*name) { ui::toast("Donnez un nom au canal", ui::Toast::Warn); ui::focus(g_f1); return; }
  if (!msg::normalize_psk(lv_textarea_get_text(g_f2), b64, sizeof b64)) {
    ui::toast("Clé invalide : 16 ou 32 octets en base64 ou en hexadécimal", ui::Toast::Error);
    ui::focus(g_f2);
    return;
  }
  char nm[32];   // MeshCore keeps 31 bytes: cut on a character boundary
  size_t nl = msg::utf8_fit(name, sizeof nm - 1);
  memcpy(nm, name, nl);
  nm[nl] = 0;
  if (open_channel_named(nm)) { ui::toast("Ce canal existe déjà", ui::Toast::Warn); return; }
  if (!mesh_api::channel_add(nm, b64)) { ui::toast("Plus de place pour un canal", ui::Toast::Error); return; }
  ui::toast("Canal rejoint", ui::Toast::Ok);
  open_channel_named(nm);
}

void build_join_key(lv_obj_t* root) {
  ui::header(root, "Canal privé");
  lv_obj_t* col = screen_column(root);
  field_label(col, "Nom");
  g_f1 = ui::textarea(col, "Club radio", true);
  lv_textarea_set_max_length(g_f1, msg::MAX_URL);   // room for a pasted meshcore:// link
  field_label(col, "Clé partagée");
  g_f2 = ui::textarea(col, "Clé ou lien meshcore://", true);
  lv_obj_set_style_text_font(g_f2, ui::font_small, 0);
  lv_textarea_set_max_length(g_f2, msg::MAX_URL);
  lv_obj_add_event_cb(g_f1, [](lv_event_t*) {   // Enter: a pasted link joins at once, else on to the key
    if (!pasted_link(lv_textarea_get_text(g_f1))) ui::focus(g_f2);
  }, LV_EVENT_READY, nullptr);
  enter_submits(g_f2, join_key_cb);
  submit_row(col, "Rejoindre", join_key_cb);
  ui::focus(g_f1);
}

char g_share_name[32];
int g_share_slot = -1;

static void create_cb(lv_event_t*) {
  const char* name = lv_textarea_get_text(g_f1);
  if (!*name) { ui::toast("Donnez un nom au canal", ui::Toast::Warn); return; }
  char nm[32];   // MeshCore keeps 31 bytes: cut on a character boundary
  size_t nl = msg::utf8_fit(name, sizeof nm - 1);
  memcpy(nm, name, nl);
  nm[nl] = 0;
  if (nm[0] == '#') { ui::toast("Un nom en # désigne un canal public", ui::Toast::Warn); return; }
  mesh_api::Channel ch;
  for (int i = 0; mesh_api::channel_at(i, ch); i++)
    if (!strcmp(ch.name, nm)) { ui::toast("Ce nom est déjà pris", ui::Toast::Warn); return; }
  uint8_t key[16];
  char b64[32];
  msgmesh::random_bytes(key, sizeof key);
  msg::base64_encode(key, sizeof key, b64, sizeof b64);
  if (!mesh_api::channel_add(nm, b64)) { ui::toast("Plus de place pour un canal", ui::Toast::Error); return; }
  Conv* c = msgstore::add_channel(nm);
  snprintf(g_share_name, sizeof g_share_name, "%s", nm);
  g_share_slot = channel_slot(c);
  g_conv = c;
  show(View::ShareKey);
}

void build_create_private(lv_obj_t* root) {
  ui::header(root, "Créer un canal");
  lv_obj_t* col = screen_column(root);
  field_label(col, "Nom");
  g_f1 = ui::textarea(col, "Famille, Club vélo…", true);
  lv_textarea_set_max_length(g_f1, 30);
  enter_submits(g_f1, create_cb);
  hint(col, "Une clé aléatoire est créée sur l’appareil. Seuls ceux qui la reçoivent pourront lire ce canal.");
  submit_row(col, "Créer", create_cb);
  ui::focus(g_f1);
}

// ---------------------------------------------------------------- contacts
// One page of rows at a time: up to 350 contacts would exhaust internal RAM as LVGL objects.
static constexpr int CONTACT_PAGE = 30;
static mesh_api::Contact* g_people;   // chat contacts, most recently heard first (PSRAM)
static int g_npeople, g_page_at;
static lv_obj_t *g_find, *g_people_list;

void contacts_free() {
  free(g_people);
  g_people = nullptr;
  g_npeople = 0;
}

static void load_people() {
  contacts_free();
  int n = mesh_api::contact_count();
  if (n <= 0) return;
  g_people = (mesh_api::Contact*)malloc(sizeof(mesh_api::Contact) * n);
  if (!g_people) return;
  for (int i = 0; i < n; i++)
    if (mesh_api::contact_at(i, g_people[g_npeople]) && g_people[g_npeople].type == mesh_api::TYPE_CHAT) g_npeople++;
  qsort(g_people, g_npeople, sizeof *g_people, [](const void* a, const void* b) {
    uint32_t x = ((const mesh_api::Contact*)a)->last_heard, y = ((const mesh_api::Contact*)b)->last_heard;
    return x < y ? 1 : x > y ? -1 : 0;
  });
}

static void contact_cb(lv_event_t* e) { open_dm(g_people[(int)(intptr_t)lv_event_get_user_data(e)].pub_key); }

static lv_obj_t* people_rows();
static void page_async(void* dir) {
  if (g_view != View::Contacts || !g_root) return;
  g_page_at += (int)(intptr_t)dir * CONTACT_PAGE;
  lv_group_focus_obj(g_find);   // never clean the focused row
  if (lv_obj_t* first = people_rows()) lv_group_focus_obj(first);
}
static void page_cb(lv_event_t* e) { lv_async_call(page_async, lv_event_get_user_data(e)); }

// Typing with a row focused goes on filtering.
static void row_key(lv_event_t* e) {
  uint32_t k = lv_event_get_key(e);
  if (k < 32 || k >= 127) return;
  lv_group_focus_obj(g_find);
  lv_textarea_add_char(g_find, k);
}

// Rebuilds the rows for the query and page; returns the first contact row.
static lv_obj_t* people_rows() {
  lv_obj_clean(g_people_list);
  const char* q = lv_textarea_get_text(g_find);
  int match = 0, shown = 0;
  lv_obj_t* first = nullptr;
  if (g_page_at > 0) ui::row(g_people_list, LV_SYMBOL_UP, "Précédents", nullptr, nullptr, page_cb, (void*)(intptr_t)-1);
  for (int i = 0; i < g_npeople; i++) {
    const mesh_api::Contact& ct = g_people[i];
    if (*q && !msg::fold_contains(ct.name, q)) continue;
    if (match++ < g_page_at || shown >= CONTACT_PAGE) continue;
    char detail[40];
    if (ct.path_len < 0) snprintf(detail, sizeof detail, "Chemin inconnu");
    else if (ct.path_len == 0) snprintf(detail, sizeof detail, "À portée directe");
    else snprintf(detail, sizeof detail, "%d saut%s", ct.path_len, ct.path_len > 1 ? "s" : "");
    lv_obj_t* r = ui::row(g_people_list, nullptr, ct.name, detail, nullptr, contact_cb, (void*)(intptr_t)i);
    lv_obj_t* av = avatar(r, ct.name, false, 26);
    lv_obj_move_to_index(av, 0);
    lv_obj_add_event_cb(r, row_key, LV_EVENT_KEY, nullptr);
    if (!first) first = r;
    shown++;
  }
  if (match > g_page_at + shown) {
    char t[48];
    snprintf(t, sizeof t, "Suivants (%d restants)", match - g_page_at - shown);
    ui::row(g_people_list, LV_SYMBOL_DOWN, t, nullptr, nullptr, page_cb, (void*)(intptr_t)1);
  }
  if (!match) hint(g_people_list, "Aucun contact ne porte ce nom.");
  return first;
}

void build_contacts(lv_obj_t* root) {
  ui::header(root, "Message direct");
  lv_obj_t* col = screen_column(root);
  load_people();
  g_page_at = 0;
  if (!g_npeople) {
    ui::empty_state(col, LV_SYMBOL_ENVELOPE, "Aucun contact",
                    "Les contacts apparaissent quand leurs annonces sont reçues. Patientez ou envoyez la vôtre.");
    return;
  }
  g_find = ui::textarea(col, "Chercher un nom…", true);
  lv_textarea_set_max_length(g_find, 24);
  g_people_list = lv_obj_create(col);
  lv_obj_remove_style_all(g_people_list);
  lv_obj_set_size(g_people_list, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(g_people_list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(g_people_list, 4, 0);
  lv_obj_add_event_cb(g_find, [](lv_event_t*) { g_page_at = 0; people_rows(); }, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(g_find, [](lv_event_t*) {   // Enter opens the first match
    const char* q = lv_textarea_get_text(g_find);
    for (int i = 0; i < g_npeople; i++)
      if (!*q || msg::fold_contains(g_people[i].name, q)) { open_dm(g_people[i].pub_key); return; }
  }, LV_EVENT_READY, nullptr);
  lv_obj_t* first = people_rows();
  ui::focus(first ? first : g_find);
}
}  // namespace msgapp
