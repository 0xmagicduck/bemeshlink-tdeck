// Messages: channels and direct messages. App glue, background capture, sending and delivery.
// Screens live in ui_list.cpp, ui_chat.cpp and ui_channel.cpp; formats in FORMAT.md.
#include "messages_ui.h"
#include "messages_mesh.h"
#include "msg_codec.h"
#include "core/power.h"
#include "core/sound.h"
#include "core/mesh_api.h"
#include "core/sys.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace msgapp {

lv_obj_t* g_root;
View g_view = View::List;
Conv* g_conv;
bool g_from_arg;

void my_name(char* out, size_t cap) { msgmesh::node_name(out, cap); }

int channel_slot(const Conv* c) {
  if (!c || c->kind != msgstore::CH) return -1;
  mesh_api::Channel ch;
  for (int i = 0; mesh_api::channel_at(i, ch); i++) if (!strcmp(ch.name, c->name)) return ch.idx;
  return -1;
}

static bool channel_name_of(uint8_t idx, char* out, size_t cap) {
  mesh_api::Channel ch;
  for (int i = 0; mesh_api::channel_at(i, ch); i++)
    if (ch.idx == idx) { snprintf(out, cap, "%s", ch.name); return true; }
  return false;
}

bool has_path(const Conv* c) {
  mesh_api::Contact ct;
  return c && c->kind == msgstore::DM && mesh_api::contact_find(c->key, 32, ct) && ct.path_len >= 0;
}

bool is_room(const Conv* c) {
  mesh_api::Contact ct;
  return c && c->kind == msgstore::DM && mesh_api::contact_find(c->key, 32, ct) && ct.type == mesh_api::TYPE_ROOM;
}

int max_bytes(const Conv* c) {
  if (c && c->kind == msgstore::CH) {
    char me[32];
    my_name(me, sizeof me);
    return msg::max_channel_bytes(me);
  }
  return msg::max_direct_bytes();
}

void update_badge() {
  int n = 0;
  for (int i = 0; i < msgstore::count(); i++) {
    Conv* c = msgstore::at(i);
    if (!c) continue;
    if (c->notify == msgstore::NOTIFY_ALL) n += c->unread;
    else if (c->notify == msgstore::NOTIFY_MENTIONS) n += c->unread_mentions;
  }
  ui::set_badge("messages", n);
}

void mark_read(Conv* c) {
  if (!c || (!c->unread && !c->unread_mentions)) return;
  c->unread = c->unread_mentions = 0;
  msgstore::dirty();
  update_badge();
}

// Messages we send get strictly increasing timestamps: reactions address a message by (text, ts).
static uint32_t next_ts() {
  static uint32_t last;
  uint32_t t = mesh_api::now();
  if (t <= last) t = last + 1;
  return last = t;
}

// ---------------------------------------------------------------- direct delivery
struct Pending {
  Conv* conv;
  uint8_t key[32];          // the conversation slot may be freed and reused while we wait
  uint32_t id, ts, deadline;
  uint8_t attempt, tries;   // attempt: MeshCore attempt number; tries: in this round
  uint8_t nacks;
  uint32_t acks[msg::MAX_ATTEMPTS];
  char text[msg::MAX_TEXT + 4];
};
static Pending g_pending[4];

bool is_pending(uint32_t id) {
  for (auto& p : g_pending) if (p.conv && p.id == id) return true;
  return false;
}
int pending_attempt(uint32_t id) {
  for (auto& p : g_pending) if (p.conv && p.id == id) return p.tries;
  return 0;
}

// False once the conversation was removed (or its slot handed to another contact).
static bool alive(const Pending& p) {
  return p.conv && p.conv->kind == msgstore::DM && !memcmp(p.conv->key, p.key, 32);
}

// Highest attempt number sent for a message: a later manual retry must not repeat a packet, or
// repeaters and the recipient drop it as already seen.
static struct { Conv* conv; uint32_t id; uint8_t attempt; } g_tried[8];
static int g_tried_next;
static uint8_t* tried(Conv* c, uint32_t id) {
  for (auto& t : g_tried) if (t.conv == c && t.id == id) return &t.attempt;
  return nullptr;
}

static bool transmit(Pending& p, bool flood) {
  uint32_t ack = 0, timeout = 0;
  if (!msgmesh::send_direct(p.key, p.text, p.ts, p.attempt, flood, ack, timeout)) return false;
  if (uint8_t* last = tried(p.conv, p.id)) *last = p.attempt;
  else {
    g_tried[g_tried_next] = {p.conv, p.id, p.attempt};
    g_tried_next = (g_tried_next + 1) % (int)(sizeof g_tried / sizeof g_tried[0]);
  }
  if (p.nacks < msg::MAX_ATTEMPTS) p.acks[p.nacks++] = ack;
  p.tries++;
  p.deadline = sys::millis() + timeout + 1500;
  return true;
}

static void fail(Pending& p) {
  if (!alive(p)) { p.conv = nullptr; return; }
  msgstore::set_state(p.conv, p.id, msgstore::ST_FAILED);
  uint32_t id = p.id;
  Conv* c = p.conv;
  p.conv = nullptr;
  if (g_view == View::Chat && g_conv == c) chat_set_state(id, msgstore::ST_FAILED);
}

static Pending* start_pending(Conv* c, uint32_t id, uint32_t ts, const char* text, uint8_t attempt) {
  Pending* slot = nullptr;
  for (auto& p : g_pending) if (!p.conv) { slot = &p; break; }
  if (!slot) {   // four in flight already: the oldest gives up
    slot = &g_pending[0];
    for (auto& p : g_pending) if ((int32_t)(p.deadline - slot->deadline) < 0) slot = &p;
    fail(*slot);
  }
  memset(slot, 0, sizeof *slot);
  slot->conv = c; slot->id = id; slot->ts = ts; slot->attempt = attempt;
  memcpy(slot->key, c->key, 32);
  snprintf(slot->text, sizeof slot->text, "%s", text);
  return slot;
}

static void pending_loop() {
  uint32_t now = sys::millis();
  for (auto& p : g_pending) {
    if (!p.conv || (int32_t)(now - p.deadline) < 0) continue;
    if (!alive(p)) { p.conv = nullptr; continue; }
    msg::Retry r = msg::next_retry(p.tries - 1, has_path(p.conv));
    p.attempt++;
    if (r == msg::Retry::GiveUp || !transmit(p, r == msg::Retry::Flood)) fail(p);
    else if (g_view == View::Chat && g_conv == p.conv) chat_update(p.id);
  }
}

// ---------------------------------------------------------------- echoes
// shortcut: the last 16 sent messages, in RAM; store it with the message if it should survive a reboot.
struct Sent { Conv* conv; uint32_t id, ts; msg::Heard heard; };
static Sent g_sent[16];
static int g_sent_next;

static void note_sent(Conv* c, uint32_t id, uint32_t ts) {
  for (auto& s : g_sent) if (s.conv == c && s.id == id) return;   // a retry keeps what was heard
  g_sent[g_sent_next] = Sent{c, id, ts, {}};
  g_sent_next = (g_sent_next + 1) % (int)(sizeof g_sent / sizeof g_sent[0]);
}

const msg::Heard* heard_of(const Conv* c, uint32_t id) {
  for (auto& s : g_sent) if (s.conv == c && s.id == id && s.heard.repeats) return &s.heard;
  return nullptr;
}

static void on_echo(const msgmesh::Echo& e) {
  for (auto& s : g_sent) {
    if (!s.conv || s.ts != e.ts) continue;
    bool match = e.dm ? s.conv->kind == msgstore::DM && !memcmp(s.conv->key, e.key, 32)
                      : s.conv->kind == msgstore::CH && channel_slot(s.conv) == e.idx;
    if (!match) continue;
    msg::heard_add(s.heard, e.relay, e.relay_len, e.hops, e.direct, e.snr);
    if (g_view == View::Chat && g_conv == s.conv) chat_update(s.id);
    return;
  }
}

static void on_ack(uint32_t ack) {
  for (auto& p : g_pending) {
    if (!p.conv) continue;
    for (int i = 0; i < p.nacks; i++) {
      if (p.acks[i] != ack) continue;
      if (!alive(p)) { p.conv = nullptr; return; }
      msgstore::set_state(p.conv, p.id, msgstore::ST_DELIVERED);
      Conv* c = p.conv;
      uint32_t id = p.id;
      p.conv = nullptr;
      if (g_view == View::Chat && g_conv == c) chat_set_state(id, msgstore::ST_DELIVERED);
      return;
    }
  }
}

bool send_text(Conv* c, const char* text) {
  if (!c || !*text) return false;
  if ((int)strlen(text) > max_bytes(c)) { ui::toast("Message trop long", ui::Toast::Warn); return false; }
  char me[32];
  my_name(me, sizeof me);
  uint32_t ts = next_ts();
  if (c->kind == msgstore::CH) {
    int slot = channel_slot(c);
    bool ok = slot >= 0 && msgmesh::send_channel((uint8_t)slot, text, ts, c->scope_mode, c->scope);
    uint8_t flags = msgstore::with_state(msgstore::F_OUT, ok ? msgstore::ST_NONE : msgstore::ST_FAILED);
    uint32_t id = msgstore::add_message(c, flags, ts, 0xFF, 0, me, text);
    if (ok && id) note_sent(c, id, ts);
    if (g_view == View::Chat && g_conv == c) {
      Msg m{}; m.id = id; m.ts = ts; m.flags = flags; m.hops = 0xFF;
      snprintf(m.sender, sizeof m.sender, "%s", me);
      snprintf(m.text, sizeof m.text, "%s", text);
      chat_add(m);
    }
    if (!ok) ui::toast(slot < 0 ? "Ce canal n’existe plus" : "Envoi impossible, réessayez", ui::Toast::Error);
    return ok;
  }
  uint8_t flags = msgstore::with_state(msgstore::F_OUT, msgstore::ST_SENDING);
  uint32_t id = msgstore::add_message(c, flags, ts, 0xFF, 0, me, text);
  if (!id) return false;
  Pending* p = start_pending(c, id, ts, text, 0);
  bool ok = transmit(*p, false);
  if (ok) note_sent(c, id, ts);
  if (!ok) {
    p->conv = nullptr;
    flags = msgstore::with_state(msgstore::F_OUT, msgstore::ST_FAILED);
    msgstore::set_state(c, id, msgstore::ST_FAILED);
  }
  if (g_view == View::Chat && g_conv == c) {
    Msg m{}; m.id = id; m.ts = ts; m.flags = flags; m.hops = 0xFF;
    snprintf(m.sender, sizeof m.sender, "%s", me);
    snprintf(m.text, sizeof m.text, "%s", text);
    chat_add(m);
  }
  if (!ok) ui::toast("Contact introuvable : envoi impossible", ui::Toast::Error);
  return ok;
}

// Manual retry of a failed message: same timestamp (the recipient may already have it), next
// attempt numbers, and a fresh round of up to three tries.
void retry(Conv* c, uint32_t id) {
  Msg* tmp = (Msg*)malloc(sizeof(Msg) * msgstore::KEEP);   // reloads the history to find the text
  if (!tmp) return;
  int n = msgstore::load(c, tmp, msgstore::KEEP);
  struct Free { Msg* p; ~Free() { free(p); } } guard{tmp};
  for (int i = 0; i < n; i++) {
    if (tmp[i].id != id) continue;
    if (c->kind == msgstore::CH) {
      int slot = channel_slot(c);
      if (slot >= 0 && msgmesh::send_channel((uint8_t)slot, tmp[i].text, tmp[i].ts, c->scope_mode, c->scope)) {
        note_sent(c, id, tmp[i].ts);
        msgstore::set_state(c, id, msgstore::ST_NONE);
        if (g_view == View::Chat && g_conv == c) chat_set_state(id, msgstore::ST_NONE);
      } else {
        ui::toast("Envoi impossible, réessayez", ui::Toast::Error);
      }
    } else {
      uint8_t* last = tried(c, id);
      uint8_t next = last && *last >= msg::MAX_ATTEMPTS ? *last + 1 : msg::MAX_ATTEMPTS;
      if (strlen(tmp[i].text) > msg::MAX_TEXT - 2) next = msg::MAX_ATTEMPTS;   // no room for a higher number
      Pending* p = start_pending(c, id, tmp[i].ts, tmp[i].text, next);
      if (transmit(*p, !has_path(c))) {
        note_sent(c, id, tmp[i].ts);
        msgstore::set_state(c, id, msgstore::ST_SENDING);
        if (g_view == View::Chat && g_conv == c) chat_set_state(id, msgstore::ST_SENDING);
      } else {
        p->conv = nullptr;
        ui::toast("Envoi impossible, réessayez", ui::Toast::Error);
      }
    }
    return;
  }
}

void react(Conv* c, const Msg& m, const char* emoji) {
  char wire[96];
  bool channel = c->kind == msgstore::CH;
  if (msg::build_reaction(wire, sizeof wire, channel, emoji, m.sender, m.text, m.ts) < 0) return;
  uint32_t ts = next_ts();
  bool ok;
  if (channel) {
    int slot = channel_slot(c);
    ok = slot >= 0 && msgmesh::send_channel((uint8_t)slot, wire, ts, c->scope_mode, c->scope);
  } else {
    uint32_t ack, timeout;   // one attempt: a lost reaction is not worth three
    ok = msgmesh::send_direct(c->key, wire, ts, 0, false, ack, timeout);
  }
  if (!ok) { ui::toast("Réaction non envoyée", ui::Toast::Error); return; }
  char me[32];
  my_name(me, sizeof me);
  msgstore::add_reaction(c, true, me, wire);
  if (g_view == View::Chat && g_conv == c) chat_react(true, wire);
}

void leave(Conv* c) {
  int slot = channel_slot(c);
  if (slot >= 0) mesh_api::channel_remove((uint8_t)slot);
  for (auto& s : g_sent) if (s.conv == c) s.conv = nullptr;   // the slot may host another conversation
  draft_forget(c);
  msgstore::remove(c);
  msgstore::flush(true);
  update_badge();
}

// ---------------------------------------------------------------- incoming
static bool viewing(const Conv* c) { return g_root && g_view == View::Chat && g_conv == c; }

static char g_toast[128];
static int g_toast_count;
static bool g_toast_mention;

// Toast for a message arriving elsewhere. Direct messages count as mentions for the
// "mentions only" mode: they are addressed to us.
static void notify(Conv* c, const char* who, const char* body, bool mention) {
  bool direct = c->kind == msgstore::DM;
  if (c->notify == msgstore::NOTIFY_MUTE || (c->notify == msgstore::NOTIFY_MENTIONS && !mention && !direct)) return;
  sound::notify(direct || mention ? sound::Kind::Direct : sound::Kind::Channel);
  if (g_root && g_view == View::List) return;   // the list shows it already
  char pv[64];
  msgstore::make_preview(pv, sizeof pv, false, false, nullptr, body);
  if (c->kind == msgstore::CH || strcmp(who, c->name)) snprintf(g_toast, sizeof g_toast, "%s · %s\n%s", c->name, who, pv);
  else snprintf(g_toast, sizeof g_toast, "%s\n%s", who, pv);
  g_toast_mention |= mention;
  g_toast_count++;
}

// Toasts do not stack: a burst shows one, then a summary once the first has gone.
static void toast_loop() {
  static uint32_t shown_at;
  uint32_t now = sys::millis();
  if (!g_toast_count || (shown_at && now - shown_at < 2800)) return;
  if (g_toast_count > 1) snprintf(g_toast, sizeof g_toast, "%d nouveaux messages", g_toast_count);
  ui::toast(g_toast, g_toast_mention ? ui::Toast::Warn : ui::Toast::Info);
  shown_at = now;
  g_toast_count = 0;
  g_toast_mention = false;
}

// Direct messages can arrive twice (a retry crossed our ack); same sender, time and text = same message.
static bool seen_dm(const uint8_t* key, uint32_t ts, const char* text) {
  static struct { uint8_t key[4]; uint32_t ts, h; } seen[8];
  static int next;
  uint32_t h = 2166136261u;
  for (const char* p = text; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  for (auto& s : seen) if (s.ts == ts && s.h == h && !memcmp(s.key, key, 4)) return true;
  memcpy(seen[next].key, key, 4); seen[next].ts = ts; seen[next].h = h;
  next = (next + 1) % 8;
  return false;
}

static void deliver(Conv* c, const char* sender, const char* body, uint32_t ts, uint8_t hops, float snr) {
  char me[32];
  my_name(me, sizeof me);
  bool channel = c->kind == msgstore::CH;
  msg::Reaction r;
  if (msg::parse_reaction(body, channel, r)) {
    msgstore::add_reaction(c, false, sender, body);
    if (viewing(c)) chat_react(false, body);
    return;
  }
  bool mention = msg::mentions_me(body, me);
  uint8_t flags = mention ? msgstore::F_MENTION : 0;
  int8_t snr4 = (int8_t)(snr * 4);
  uint32_t id = msgstore::add_message(c, flags, ts, hops, snr4, sender, body, mesh_api::now());
  if (!id) return;
  if (viewing(c)) {
    Msg m{}; m.id = id; m.ts = ts; m.flags = flags; m.hops = hops; m.snr4 = snr4;
    snprintf(m.sender, sizeof m.sender, "%s", sender);
    snprintf(m.text, sizeof m.text, "%s", body);
    chat_add(m);
  } else {
    c->unread++;
    if (mention) c->unread_mentions++;
    update_badge();
    notify(c, channel || strcmp(sender, c->name) ? sender : c->name, body, mention);
    if (g_root && g_view == View::List) list_refresh();
  }
}

static void on_event(const mesh_api::Event& ev, void*) {
  msgmesh::Echo echo;
  if (msgmesh::on_event(ev, echo)) { on_echo(echo); return; }
  switch (ev.type) {
    case mesh_api::EV_CHANNEL_MSG: {
      char name[32], sender[32];
      if (!ev.text || !channel_name_of(ev.channel_idx, name, sizeof name)) return;
      Conv* c = msgstore::add_channel(name);
      if (!c) return;
      const char* body;
      msg::split_channel_text(ev.text, sender, sizeof sender, &body);
      uint32_t ts = msgmesh::channel_sender_ts(ev.channel_idx, ev.text, ev.ts);
      deliver(c, sender, body, ts, ev.hops, ev.snr);
      break;
    }
    case mesh_api::EV_DIRECT_MSG: {
      if (!ev.contact || !ev.text || seen_dm(ev.contact->pub_key, ev.ts, ev.text)) return;
      Conv* c = msgstore::add_dm(ev.contact->pub_key, ev.contact->name);
      if (!c) break;
      char author[32];
      snprintf(author, sizeof author, "%s", ev.contact->name);
      if (ev.author) {   // a room post: name whoever wrote it, else their key prefix
        mesh_api::Contact who;
        if (mesh_api::contact_find(ev.author, 4, who)) snprintf(author, sizeof author, "%s", who.name);
        else snprintf(author, sizeof author, "%02x%02x%02x%02x", ev.author[0], ev.author[1], ev.author[2], ev.author[3]);
      }
      deliver(c, author, ev.text, ev.ts, ev.hops, ev.snr);
      break;
    }
    case mesh_api::EV_ACK:
      on_ack(ev.ack);
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------- navigation
void show(View v) {
  if (!g_root) return;
  if (g_view == View::Chat) chat_destroy();   // keeps the draft, also when one chat opens another
  sheet_close();
  g_view = v;
  lv_obj_clean(g_root);
  lv_group_remove_all_objs(ui::group());
  switch (v) {
    case View::List: build_list(g_root); break;
    case View::Chat: build_chat(g_root); break;
    case View::Settings: build_settings(g_root); break;
    case View::NewMenu: build_new_menu(g_root); break;
    case View::JoinHashtag: build_join_hashtag(g_root); break;
    case View::JoinKey: build_join_key(g_root); break;
    case View::CreatePrivate: build_create_private(g_root); break;
    case View::ShareKey: build_share_key(g_root); break;
    case View::Contacts: build_contacts(g_root); break;
    case View::Search: build_search(g_root); break;
  }
}

static bool g_back_to_search;   // a chat opened from search goes back to it

void leave_for_map(double lat, double lon) {
  char arg[48];
  snprintf(arg, sizeof arg, "at:%.6f,%.6f", lat, lon);
  ui::open("map", arg);
}

void open_chat(Conv* c) {
  if (!c) return;
  g_back_to_search = g_view == View::Search;
  g_conv = c;
  show(View::Chat);
}

static void sync_channels() {   // every configured channel has a conversation, even before a message
  mesh_api::Channel ch;
  for (int i = 0; mesh_api::channel_at(i, ch); i++) msgstore::add_channel(ch.name);
}

static void open_from_arg(const char* arg) {
  if (!strncmp(arg, "dm:", 3) && strlen(arg) >= 3 + 64) {
    uint8_t key[32];
    for (int i = 0; i < 32; i++) {
      unsigned v = 0;
      sscanf(arg + 3 + 2 * i, "%2x", &v);
      key[i] = (uint8_t)v;
    }
    mesh_api::Contact ct;
    Conv* c = msgstore::find_dm(key);
    if (!c && mesh_api::contact_find(key, 32, ct)) c = msgstore::add_dm(key, ct.name);
    if (c) { g_from_arg = true; open_chat(c); return; }
  } else if (!strncmp(arg, "ch:", 3)) {
    char name[32];
    Conv* c = channel_name_of((uint8_t)atoi(arg + 3), name, sizeof name) ? msgstore::add_channel(name) : nullptr;
    if (c) { g_from_arg = true; open_chat(c); return; }
  }
  show(View::List);
}

static void create(lv_obj_t* root) {
  g_root = root;
  g_from_arg = false;
  // back from the map or a node: the chat again (Home instead of back starts from the list)
  bool in_chat = ui::came_back() && g_view == View::Chat && g_conv && g_conv->kind;
  g_view = View::List;
  sync_channels();
  const char* arg = ui::open_arg();
  if (arg && *arg) open_from_arg(arg);
  else if (in_chat) open_chat(g_conv);
  else show(View::List);
}

static void destroy() {
  if (g_view == View::Chat) chat_destroy();
  sheet_close();
  contacts_free();
  msgstore::flush(true);
  g_root = nullptr;
}

static bool on_back() {
  if (sheet_is_open()) { sheet_close(); return true; }
  switch (g_view) {
    case View::List: return false;
    case View::Chat:
      if (chat_on_back()) return true;
      if (g_from_arg) return false;
      show(g_back_to_search ? View::Search : View::List);
      return true;
    case View::Settings: show(View::Chat); return true;
    case View::ShareKey: show(g_conv ? View::Settings : View::List); return true;
    case View::JoinHashtag: case View::JoinKey: case View::CreatePrivate: case View::Contacts:
      show(View::NewMenu); return true;
    case View::NewMenu: case View::Search: show(View::List); return true;
  }
  return false;
}

static void boot() {
  msgmesh::begin();
  msgstore::begin();
  power::at_off([] { msgstore::flush(true); });
  mesh_api::subscribe(on_event, nullptr);
  update_badge();
}

static void bg_loop() {
  msgmesh::poll();
  pending_loop();
  toast_loop();
  static uint32_t last_flush;
  uint32_t now = sys::millis();
  if (now - last_flush > 3000) { last_flush = now; msgstore::flush(); }
}
}  // namespace msgapp

App app_messages = {"messages", "Messages", LV_SYMBOL_ENVELOPE, 0, msgapp::create, msgapp::destroy,
                    msgapp::on_back, msgapp::boot, msgapp::bg_loop, false};
