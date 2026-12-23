// Internal to the messages app: shared state and the screens (list, chat, settings, forms).
#pragma once
#include <lvgl.h>
#include "ui/ui.h"
#include "msg_store.h"

namespace msgapp {

using msgstore::Conv;
using msgstore::Msg;

enum class View : uint8_t { List, Chat, Settings, NewMenu, JoinHashtag, JoinKey, CreatePrivate, ShareKey, Contacts, Search };

// ---- app state (messages.cpp) ----
extern lv_obj_t* g_root;          // app root while on screen, else nullptr
extern View g_view;
extern Conv* g_conv;              // conversation of Chat / Settings / ShareKey
extern bool g_from_arg;           // opened straight into a chat by another app
extern uint32_t g_jump_id;        // Chat opens on this message (search), 0 = at the bottom
void show(View v);                // rebuilds the screen for v
void open_chat(Conv* c);
int channel_slot(const Conv* c);  // mesh slot of a channel conversation, -1 when gone
bool has_path(const Conv* c);
bool is_room(const Conv* c);      // a room server: posts carry their author
void leave_for_map(double lat, double lon);   // shows a position; coming back reopens the chat
void my_name(char* out, size_t cap);
int max_bytes(const Conv* c);     // text limit for this conversation
// Sends body (with an optional reply prefix already included). False with a toast on failure.
bool send_text(Conv* c, const char* text);
void retry(Conv* c, uint32_t id);
bool is_pending(uint32_t id);     // a direct message still waiting for its ack
int pending_attempt(uint32_t id); // 1-based attempt number shown while retrying
// Repeaters heard relaying one of our recent messages; nullptr when none (kept in RAM only).
const msg::Heard* heard_of(const Conv* c, uint32_t id);
void react(Conv* c, const Msg& m, const char* emoji);
void mark_read(Conv* c);
void update_badge();
void leave(Conv* c);              // removes a channel (slot + history)
// Joins the channel or adds the contact of a meshcore:// link, then opens it. False with a toast.
bool join_link(const char* url);
const char* draft_of(const Conv* c);   // text left in the composer, nullptr when none (RAM only)
void draft_forget(const Conv* c);

// ---- screens ----
void build_list(lv_obj_t* root);
void build_chat(lv_obj_t* root);
void build_settings(lv_obj_t* root);
void build_new_menu(lv_obj_t* root);
void build_join_hashtag(lv_obj_t* root);
void build_join_key(lv_obj_t* root);
void build_create_private(lv_obj_t* root);
void build_share_key(lv_obj_t* root);
void build_contacts(lv_obj_t* root);
void contacts_free();
void build_search(lv_obj_t* root);
// Live updates while a screen is up (called by the event handlers).
void list_refresh();
void chat_add(const Msg& m);                // a new message in the open chat
void chat_update(uint32_t id);              // redraws a bubble (retry count, reactions)
void chat_set_state(uint32_t id, uint8_t state);
bool chat_react(bool mine, const char* raw); // folds a reaction into the open chat, true if matched
void chat_destroy();                         // frees chat memory and timers
bool chat_on_back();                         // closes sheets / reply bar first
extern char g_share_name[32];               // ShareKey: channel just created or shared
extern int g_share_slot;

// ---- local UI kit (ui_kit.cpp); candidates for ui:: ----
using ui::icon_button;
lv_obj_t* avatar(lv_obj_t* parent, const char* name, bool channel, int size);
lv_color_t sender_color(const char* name);
lv_obj_t* pill(lv_obj_t* parent, const char* text, bool strong);
// Bottom sheet with its own focus group; content goes in the returned column.
lv_obj_t* sheet_open(const char* title);
// Same modal behaviour on an opaque screen below the status bar; returns it, empty, for the caller's layout.
lv_obj_t* sheet_open_full();
// Call once the sheet is filled: moves its focusables into the sheet group, focuses `focus`.
void sheet_finish(lv_obj_t* body, lv_obj_t* focus);
void sheet_close();
bool sheet_is_open();
lv_obj_t* choice_row(lv_obj_t* list, const char* title, const char* detail, bool selected, lv_event_cb_t cb, void* user);
lv_obj_t* hint(lv_obj_t* parent, const char* text);
void yellow_key(lv_obj_t* b);   // solid focus for a small emoji button
lv_obj_t* screen_column(lv_obj_t* root);   // ui::column with the app's spacing
void format_clock(uint32_t ts, char* out, size_t cap);   // "14:02"
void format_day(uint32_t ts, char* out, size_t cap);     // "Aujourd’hui", "Hier", "jeudi 17 décembre"
void format_ago(uint32_t ts, char* out, size_t cap);     // list column
}  // namespace msgapp
