// Chat view: history as bubbles, composer with byte counter, replies, reactions, insert sheet.
#include "messages_ui.h"
#include "msg_codec.h"
#include "core/mesh_api.h"
#include "core/gps.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace msgapp {

static constexpr int CAP = msgstore::KEEP + 20;
static constexpr int PAGE = 20;          // bubbles rendered at a time (LVGL objects live in internal RAM)
static constexpr int BUBBLE_W = 232;
static constexpr int MAX_RENDERED = 3 * PAGE;   // bubbles kept while a busy chat stays open
static constexpr int MAX_LINKS = 3;      // links of one message offered as QR codes

static Msg* g_msgs;                      // oldest first, malloc'd (PSRAM)
static int g_n;
static int g_from;                       // first rendered index
static lv_obj_t *g_scroll, *g_more, *g_empty, *g_gear;
static lv_obj_t *g_bar, *g_ta, *g_plus, *g_send, *g_count;
static lv_obj_t *g_reply_bar, *g_reply_x;
static char g_reply_prefix[96];          // "@[name]\n>snippet\n" while replying
static char g_me[32];
static bool g_channel, g_room;
static char g_reply_who[48], g_reply_pv[64];   // what the reply bar shows
static Conv* g_chat_conv;                // the conversation on screen (g_conv may already be the next one)

// ---------------------------------------------------------------- drafts
// shortcut: the last 6 unsent texts, in RAM; write them to storage if they should survive a reboot.
struct Draft { char path[24], text[msg::MAX_TEXT + 4], reply[96], who[48], pv[64]; };
static constexpr int DRAFTS = 6;
static Draft* g_drafts;
static int g_draft_next;

static Draft* find_draft(const Conv* c) {
  if (!g_drafts || !c) return nullptr;
  char p[24];
  msgstore::path_of(c, p, sizeof p);   // the identity of a conversation: slots are reused
  for (int i = 0; i < DRAFTS; i++) if (!strcmp(g_drafts[i].path, p)) return &g_drafts[i];
  return nullptr;
}
const char* draft_of(const Conv* c) {
  Draft* d = find_draft(c);
  return d ? d->text : nullptr;
}
void draft_forget(const Conv* c) {
  if (Draft* d = find_draft(c)) d->path[0] = 0;
}
static void draft_save(const Conv* c, const char* text) {
  draft_forget(c);
  if (!*text) return;
  if (!g_drafts) g_drafts = (Draft*)calloc(DRAFTS, sizeof(Draft));
  if (!g_drafts) return;
  Draft& d = g_drafts[g_draft_next];
  g_draft_next = (g_draft_next + 1) % DRAFTS;
  msgstore::path_of(c, d.path, sizeof d.path);
  snprintf(d.text, sizeof d.text, "%s", text);
  snprintf(d.reply, sizeof d.reply, "%s", g_reply_prefix);
  snprintf(d.who, sizeof d.who, "%s", g_reply_who);
  snprintf(d.pv, sizeof d.pv, "%s", g_reply_pv);
}

static Msg* find(uint32_t id) {
  for (int i = g_n - 1; i >= 0; i--) if (g_msgs[i].id == id) return &g_msgs[i];
  return nullptr;
}

// ---------------------------------------------------------------- bubble
static lv_obj_t* small(lv_obj_t* parent, const char* text, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, ui::font_small, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

// Body text; @[mentions] get their own colour (ours stands out more), links are underlined.
static void body_text(lv_obj_t* parent, const char* text, bool own, int max_w) {
  msg::Span sp[6];
  int n = msg::find_mentions(text, g_me, sp, 6);
  msg::Link lk[MAX_LINKS];
  int nl = msg::find_links(text, lk, MAX_LINKS);
  lv_color_t base = own ? ui::color::on_accent : ui::color::text;
  if (n == 0 && nl == 0) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(l, base, 0);
    lv_obj_set_width(l, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(l, max_w, 0);
    return;
  }
  lv_obj_t* sg = lv_spangroup_create(parent);
  lv_spangroup_set_mode(sg, LV_SPAN_MODE_BREAK);
  lv_obj_remove_flag(sg, LV_OBJ_FLAG_CLICKABLE);   // unlike a label it would take the bubble's taps
  lv_obj_set_style_text_color(sg, base, 0);
  lv_obj_set_style_text_font(sg, ui::font_body, 0);
  enum Kind { Plain, Mention, MentionMe, Url };
  auto add = [&](const char* s, size_t len, Kind kind) {
    if (!len) return;
    char buf[msg::MAX_TEXT + 4];
    if (len >= sizeof buf) len = sizeof buf - 1;
    memcpy(buf, s, len); buf[len] = 0;
    lv_span_t* span = lv_spangroup_new_span(sg);
    lv_span_set_text(span, buf);
    if (kind == Plain) return;
    lv_style_t* st = lv_span_get_style(span);
    if (own || kind == Url) lv_style_set_text_decor(st, LV_TEXT_DECOR_UNDERLINE);
    if (!own) lv_style_set_text_color(st, kind == MentionMe ? ui::color::accent : ui::color::info);
  };
  size_t at = 0;
  for (int i = 0, j = 0; i < n || j < nl;) {   // both lists are in text order: merge them
    bool m = j >= nl || (i < n && sp[i].start < lk[j].start);
    size_t start = m ? sp[i].start : lk[j].start, len = m ? sp[i].len : lk[j].len;
    if (start < at) { m ? i++ : j++; continue; }   // a link inside a mention: the mention wins
    add(text + at, start - at, Plain);
    if (m) {
      char shown[40];   // "@[Name]" is shown as "@Name"
      int l = snprintf(shown, sizeof shown, "@%.*s", (int)len - 3, text + start + 2);
      add(shown, l < (int)sizeof shown ? (size_t)l : sizeof shown - 1, sp[i].me ? MentionMe : Mention);
      i++;
    } else {
      add(text + start, len, Url);
      j++;
    }
    at = start + len;
  }
  add(text + at, strlen(text) - at, Plain);
  lv_spangroup_refr_mode(sg);
  int32_t w = (int32_t)lv_spangroup_get_expand_width(sg, (uint32_t)max_w);
  lv_obj_set_width(sg, w < max_w ? w + 1 : max_w);
  lv_obj_set_height(sg, LV_SIZE_CONTENT);
}

static void meta_text(const Msg& m, char* out, size_t cap, lv_color_t& color, bool own) {
  char t[8];
  format_clock(m.ts, t, sizeof t);
  color = own ? ui::color::on_accent : ui::color::text_faint;
  uint8_t st = msgstore::state_of(m.flags);
  if (own) {
    if (!g_channel && st == msgstore::ST_SENDING) {
      int tries = pending_attempt(m.id);
      if (!is_pending(m.id)) snprintf(out, cap, "%s · non confirmé", t);
      else if (tries > 1) snprintf(out, cap, "%s · nouvel essai %d/%d", t, tries, msg::MAX_ATTEMPTS);
      else snprintf(out, cap, "%s · envoi…", t);
    } else if (st == msgstore::ST_DELIVERED) {
      snprintf(out, cap, "%s · " LV_SYMBOL_OK " remis", t);
    } else if (st == msgstore::ST_FAILED) {
      snprintf(out, cap, LV_SYMBOL_WARNING " %s · %s · réessayer", t, g_channel ? "non envoyé" : "non remis");
      color = ui::color::danger;
    } else {
      snprintf(out, cap, "%s", t);
    }
    if (const msg::Heard* h = st != msgstore::ST_FAILED ? heard_of(g_conv, m.id) : nullptr) {
      size_t l = strlen(out);
      if (h->n) snprintf(out + l, cap - l, " · %u relais", h->n);
      else snprintf(out + l, cap - l, " · relayé");
    }
    return;
  }
  if (m.hops == 0) snprintf(out, cap, "%s · direct", t);
  else if (m.hops != 0xFF) snprintf(out, cap, "%s · %u saut%s", t, m.hops, m.hops > 1 ? "s" : "");
  else snprintf(out, cap, "%s", t);
}

static void open_actions(uint32_t id);

static void bubble_click(lv_event_t* e) { open_actions((uint32_t)(uintptr_t)lv_event_get_user_data(e)); }

// Typing while a bubble has focus goes to the composer.
static void bubble_key(lv_event_t* e) {
  uint32_t k = lv_event_get_key(e);
  if (k < 32 || k >= 127 || !g_ta) return;
  ui::focus(g_ta);
  lv_textarea_add_char(g_ta, k);
}

static bool same_day(uint32_t a, uint32_t b);

// Same author shortly after: the name is not repeated.
static bool continues(int i) {
  if (i <= 0 || i >= g_n) return false;
  const Msg& a = g_msgs[i - 1];
  const Msg& b = g_msgs[i];
  return (a.flags & msgstore::F_OUT) == (b.flags & msgstore::F_OUT) && !strcmp(a.sender, b.sender) &&
         b.ts - a.ts < 300 && same_day(a.ts, b.ts);
}

static lv_obj_t* make_bubble(lv_obj_t* parent, const Msg& m, bool cont) {
  bool own = m.flags & msgstore::F_OUT;
  uint8_t st = msgstore::state_of(m.flags);
  bool failed = own && st == msgstore::ST_FAILED;
  bool sending = own && st == msgstore::ST_SENDING && !g_channel;

  lv_obj_t* wrap = lv_obj_create(parent);
  lv_obj_remove_style_all(wrap);
  lv_obj_set_size(wrap, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(wrap, LV_FLEX_FLOW_COLUMN);
  // one track per column: the track itself must move right too
  lv_obj_set_flex_align(wrap, LV_FLEX_ALIGN_START, own ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START,
                        own ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START);
  lv_obj_remove_flag(wrap, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(wrap, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(wrap, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // the focus ring draws outside the bubble
  lv_obj_set_user_data(wrap, (void*)(uintptr_t)m.id);

  // Shared styles: bubbles are the bulk of the chat's LVGL objects (internal RAM).
  static lv_style_t st_base, st_out, st_focus_in, st_focus_out;
  static int styled = -1;
  if (styled != ui::theme::generation()) {
    styled = ui::theme::generation();
    lv_style_reset(&st_base);
    lv_style_set_width(&st_base, LV_SIZE_CONTENT);
    lv_style_set_height(&st_base, LV_SIZE_CONTENT);
    lv_style_set_max_width(&st_base, BUBBLE_W);
    lv_style_set_pad_hor(&st_base, 9);
    lv_style_set_pad_top(&st_base, 5);
    lv_style_set_pad_bottom(&st_base, 4);
    lv_style_set_pad_row(&st_base, 2);
    lv_style_set_radius(&st_base, 12);
    lv_style_set_bg_opa(&st_base, LV_OPA_COVER);
    lv_style_set_bg_color(&st_base, ui::color::surface);
    lv_style_set_layout(&st_base, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&st_base, LV_FLEX_FLOW_COLUMN);
    lv_style_reset(&st_out);
    lv_style_set_bg_color(&st_out, ui::color::accent);
    lv_style_reset(&st_focus_in);
    lv_style_set_outline_width(&st_focus_in, 2);
    lv_style_set_outline_pad(&st_focus_in, 2);
    lv_style_set_outline_color(&st_focus_in, ui::color::accent);
    lv_style_reset(&st_focus_out);
    lv_style_set_outline_color(&st_focus_out, ui::color::text);
  }
  lv_obj_t* b = lv_obj_create(wrap);
  lv_obj_remove_style_all(b);
  lv_obj_add_style(b, &st_base, 0);
  lv_obj_add_style(b, &st_focus_in, LV_STATE_FOCUS_KEY);
  if (own && !failed) {
    lv_obj_add_style(b, &st_out, 0);
    lv_obj_add_style(b, &st_focus_out, LV_STATE_FOCUS_KEY);
  }
  if (sending) lv_obj_set_style_bg_opa(b, LV_OPA_70, 0);
  if (failed) {
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, ui::color::danger, 0);
  } else if (!own && (m.flags & msgstore::F_MENTION)) {
    lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, ui::color::accent, 0);
  }
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(b, bubble_click, LV_EVENT_CLICKED, (void*)(uintptr_t)m.id);
  lv_obj_add_event_cb(b, bubble_key, LV_EVENT_KEY, nullptr);

  int inner = BUBBLE_W - 18;
  lv_color_t on = own && !failed ? ui::color::on_accent : ui::color::text;
  if ((g_channel || g_room) && !own && m.sender[0] && !cont) {
    lv_obj_t* s = small(b, m.sender, sender_color(m.sender));
    lv_obj_set_style_max_width(s, inner, 0);
  }
  msg::Reply rp;
  const char* body = m.text;
  if (msg::parse_reply(m.text, rp)) {
    body = rp.body;
    lv_obj_t* q = lv_obj_create(b);
    lv_obj_remove_style_all(q);
    lv_obj_set_size(q, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(q, inner, 0);
    lv_obj_set_style_border_side(q, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(q, 2, 0);
    lv_obj_set_style_border_color(q, own && !failed ? ui::color::on_accent : sender_color(rp.name), 0);
    lv_obj_set_style_border_opa(q, own && !failed ? LV_OPA_50 : LV_OPA_COVER, 0);
    lv_obj_set_style_pad_left(q, 6, 0);
    lv_obj_set_style_pad_ver(q, 1, 0);
    lv_obj_set_flex_flow(q, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(q, LV_OBJ_FLAG_CLICKABLE);
    bool to_me = !strcasecmp(rp.name, g_me);
    lv_obj_t* who = small(q, to_me ? "Vous" : rp.name, own && !failed ? on : sender_color(rp.name));
    lv_obj_set_style_max_width(who, inner - 8, 0);
    lv_obj_t* sn = small(q, rp.snippet, own && !failed ? on : ui::color::text_dim);
    lv_obj_set_style_text_opa(sn, own && !failed ? LV_OPA_70 : LV_OPA_COVER, 0);
    lv_obj_set_style_max_width(sn, inner - 8, 0);
  }
  body_text(b, body, own && !failed, inner);
  char meta[64];
  lv_color_t mc;
  meta_text(m, meta, sizeof meta, mc, own);
  lv_obj_t* ml = small(b, meta, mc);
  if (own && !failed) {   // the time sits bottom-right: stretch it to the bubble once the bubble has its size
    lv_obj_set_style_text_align(ml, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_add_event_cb(b, [](lv_event_t* e) {
      lv_obj_t* bb = (lv_obj_t*)lv_event_get_current_target(e);
      lv_obj_t* meta = lv_obj_get_child(bb, -1);
      int32_t w = lv_obj_get_content_width(bb);
      if (meta && lv_obj_get_width(meta) != w) lv_obj_set_width(meta, w);
    }, LV_EVENT_SIZE_CHANGED, nullptr);
  }
  if (own && !failed) lv_obj_set_style_text_opa(ml, LV_OPA_60, 0);

  if (m.nreact) {
    lv_obj_t* rx = lv_obj_create(wrap);
    lv_obj_remove_style_all(rx);
    lv_obj_set_size(rx, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(rx, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(rx, 4, 0);
    lv_obj_set_style_pad_hor(rx, 6, 0);
    lv_obj_set_style_translate_y(rx, -4, 0);
    lv_obj_remove_flag(rx, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < m.nreact; i++) {
      char t[40];
      if (m.react[i].count > 1) snprintf(t, sizeof t, "%s %u", m.react[i].emoji, m.react[i].count);
      else snprintf(t, sizeof t, "%s", m.react[i].emoji);
      lv_obj_t* p = pill(rx, t, false);
      lv_obj_set_style_border_width(p, 1, 0);
      lv_obj_set_style_border_color(p, m.react[i].mine ? ui::color::accent : ui::color::bg, 0);
      lv_obj_set_style_text_color(p, ui::color::text, 0);
    }
  }
  return wrap;
}

static lv_obj_t* bubble_of(lv_obj_t* wrap) { return lv_obj_get_child(wrap, 0); }

static bool same_day(uint32_t a, uint32_t b) {
  char x[32], y[32];
  format_day(a, x, sizeof x);
  format_day(b, y, sizeof y);
  return !strcmp(x, y);
}

static void day_sep(lv_obj_t* parent, uint32_t ts) {
  char d[40];
  format_day(ts, d, sizeof d);
  lv_obj_t* l = small(parent, d, ui::color::text_faint);
  lv_obj_set_width(l, lv_pct(100));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_ver(l, 4, 0);
}

// Focus order follows the screen: settings, earlier messages, bubbles, reply cancel, composer.
static void regroup() {
  lv_group_t* g = ui::group();
  lv_obj_t* focused = lv_group_get_focused(g);
  int32_t y = lv_obj_get_scroll_y(g_scroll);
  lv_group_remove_all_objs(g);
  if (g_gear) lv_group_add_obj(g, g_gear);
  for (uint32_t i = 0; i < lv_obj_get_child_count(g_scroll); i++) {
    lv_obj_t* c = lv_obj_get_child(g_scroll, (int32_t)i);
    if (c == g_more) lv_group_add_obj(g, lv_obj_get_child(c, 0));
    else if (lv_obj_get_user_data(c)) lv_group_add_obj(g, bubble_of(c));
  }
  if (g_reply_x) lv_group_add_obj(g, g_reply_x);
  lv_group_add_obj(g, g_ta);
  lv_group_add_obj(g, g_plus);
  lv_group_add_obj(g, g_send);
  lv_obj_scroll_to_y(g_scroll, y, LV_ANIM_OFF);
  if (focused) lv_group_focus_obj(focused);
}

static void scroll_bottom() {
  lv_obj_update_layout(g_scroll);
  lv_obj_scroll_to_y(g_scroll, LV_COORD_MAX, LV_ANIM_OFF);
}

static void render_page(int from, int to, lv_obj_t* before) {
  for (int i = from; i < to; i++) {
    if (i == 0 || !same_day(g_msgs[i - 1].ts, g_msgs[i].ts)) {
      day_sep(g_scroll, g_msgs[i].ts);
      if (before) lv_obj_move_to_index(lv_obj_get_child(g_scroll, -1), lv_obj_get_index(before));
    }
    lv_obj_t* w = make_bubble(g_scroll, g_msgs[i], continues(i));
    if (before) lv_obj_move_to_index(w, lv_obj_get_index(before));
  }
}

static void more_cb(lv_event_t*);

static void make_more() {
  if (g_more) { lv_obj_delete(g_more); g_more = nullptr; }
  if (g_from <= 0) return;
  g_more = lv_obj_create(g_scroll);
  lv_obj_remove_style_all(g_more);
  lv_obj_set_size(g_more, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(g_more, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_more, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(g_more, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_t* b = ui::button(g_more, "Messages précédents", false, more_cb, nullptr);
  lv_obj_set_height(b, 28);
  lv_obj_move_to_index(g_more, 1);   // after the spacer
}

static void more_cb(lv_event_t*) {
  int old_from = g_from;
  g_from = old_from > PAGE ? old_from - PAGE : 0;
  int32_t at = lv_obj_get_index(g_more) + 1;
  lv_obj_t* first = lv_obj_get_child(g_scroll, at);   // first item after the button
  // the separator in front of the old first message is redrawn with the page
  if (first && !lv_obj_get_user_data(first)) { lv_obj_delete(first); first = lv_obj_get_child(g_scroll, at); }
  render_page(g_from, old_from, first);
  make_more();
  regroup();
  lv_obj_update_layout(g_scroll);
  if (first) lv_obj_scroll_to_view(first, LV_ANIM_OFF);
  if (g_more) lv_group_focus_obj(lv_obj_get_child(g_more, 0));
  else if (first) lv_group_focus_obj(bubble_of(first));
}

// ---------------------------------------------------------------- composer
static int prefix_len() { return (int)strlen(g_reply_prefix); }

static void update_counter() {
  int used = (int)strlen(lv_textarea_get_text(g_ta)) + prefix_len();
  int max = max_bytes(g_conv);
  bool any = used > prefix_len();
  if (any && used * 10 >= max * 7) {   // only worth showing near the limit
    char t[16];
    snprintf(t, sizeof t, "%d", max - used);
    lv_label_set_text(g_count, t);
    lv_obj_set_style_text_color(g_count, used >= max ? ui::color::danger : used * 10 >= max * 9 ? ui::color::warn : ui::color::text_faint, 0);
    lv_obj_remove_flag(g_count, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(g_count, LV_OBJ_FLAG_HIDDEN);
  }
  lv_obj_set_style_bg_color(g_send, any ? ui::color::accent : ui::color::surface, 0);
  lv_obj_set_style_text_color(lv_obj_get_child(g_send, 0), any ? ui::color::on_accent : ui::color::text_faint, 0);
}

static void clear_reply();

static void do_send(void*) {
  if (!g_ta) return;
  const char* body = lv_textarea_get_text(g_ta);
  while (*body == ' ') body++;
  if (!*body) return;
  char full[msg::MAX_TEXT + 100];
  snprintf(full, sizeof full, "%s%s", g_reply_prefix, body);
  if (send_text(g_conv, full)) {
    lv_textarea_set_text(g_ta, "");
    clear_reply();
    update_counter();
    scroll_bottom();
  }
}

static void send_cb(lv_event_t*) { do_send(nullptr); }

static void ta_insert(lv_event_t* e) {
  static char repl[msg::MAX_TEXT + 4];
  const char* in = (const char*)lv_event_get_param(e);
  if (!in) return;
  if (!strcmp(in, "\n") || !strcmp(in, "\r")) {   // Enter sends; MeshCore text is one line anyway
    lv_textarea_set_insert_replace(g_ta, "");
    lv_async_call(do_send, nullptr);
    return;
  }
  int room = max_bytes(g_conv) - prefix_len() - (int)strlen(lv_textarea_get_text(g_ta));
  if ((int)strlen(in) <= room) return;
  size_t fit = room > 0 ? msg::utf8_fit(in, (size_t)room) : 0;
  memcpy(repl, in, fit);
  repl[fit] = 0;
  lv_textarea_set_insert_replace(g_ta, repl);
}

static void ta_changed(lv_event_t*) { update_counter(); }

static const char* const QUICK[] = {"Bien reçu, merci !", "J’arrive", "Je te rappelle", "Où es-tu ?",
                                    "Tout va bien de mon côté", "Tu me reçois ?"};
static const char* const EMOJI[] = {"\U0001F44D", "❤️", "\U0001F602", "\U0001F389", "\U0001F44F", "\U0001F525",
                                    "\U0001F60A", "\U0001F609", "\U0001F62E", "\U0001F622", "\U0001F64F", "\U0001F44B",
                                    "\U0001F440", "✅", "❌", "\U0001F4CD", "\U0001F4E1", "\U0001F680"};

static lv_obj_t* emoji_grid(lv_obj_t* parent, const char* const* list, int count, lv_event_cb_t cb) {
  lv_obj_t* grid = lv_obj_create(parent);
  lv_obj_remove_style_all(grid);
  lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_add_flag(grid, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_set_style_pad_gap(grid, 4, 0);
  lv_obj_t* first = nullptr;
  for (int i = 0; i < count; i++) {
    lv_obj_t* b = lv_button_create(grid);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 46, 32);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, ui::color::surface2, 0);
    yellow_key(b);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, list[i]);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)list[i]);
    lv_group_add_obj(ui::group(), b);
    if (!first) first = b;
  }
  return first;
}

// The emoji picker sits behind this one function so a shared ui::emoji_picker can replace it.
static void emoji_insert(lv_event_t* e) {
  const char* s = (const char*)lv_event_get_user_data(e);
  ui::emoji_used(s);
  sheet_close();
  ui::focus(g_ta);
  lv_textarea_add_text(g_ta, s);
}

static void quick_insert(lv_event_t* e) {
  const char* s = (const char*)lv_event_get_user_data(e);
  sheet_close();
  ui::focus(g_ta);
  lv_textarea_add_text(g_ta, s);
}

static void open_insert(lv_event_t*) {
  lv_obj_t* body = sheet_open("Emoji et réponses rapides");
  lv_obj_t* first = nullptr;
  if (ui::clipboard()[0]) {
    char pv[64];
    msgstore::make_preview(pv, sizeof pv, false, false, nullptr, ui::clipboard());
    first = ui::row(body, ui::icon::INBOX, "Coller", pv, nullptr, [](lv_event_t*) {
      sheet_close();
      ui::focus(g_ta);
      lv_textarea_add_text(g_ta, ui::clipboard());
    }, nullptr);
  }
  static char here[32];
  gps::Fix fix = gps::fix();
  mesh_api::SelfInfo self = mesh_api::self();
  bool live = gps::enabled() && fix.valid;
  if (live || self.lat != 0 || self.lon != 0) {
    snprintf(here, sizeof here, "%.5f, %.5f", live ? fix.lat : self.lat, live ? fix.lon : self.lon);
    lv_obj_t* r = ui::row(body, ui::icon::LOCATION, "Ma position", live ? "Position GPS" : "Position annoncée", nullptr, quick_insert, here);
    if (!first) first = r;
  }
  static const char* recent[6];   // the grid keeps pointers: static, refreshed each time the sheet opens
  int nr = ui::emoji_recent(recent, 6);
  if (nr) {
    ui::section(body, "RÉCENTS");
    lv_obj_t* g = emoji_grid(body, recent, nr, emoji_insert);
    if (!first) first = g;
    ui::section(body, "EMOJI");
  }
  lv_obj_t* g = emoji_grid(body, EMOJI, (int)(sizeof EMOJI / sizeof EMOJI[0]), emoji_insert);
  if (!first) first = g;
  ui::row(body, ui::icon::SMILE, "Tous les emoji", nullptr, nullptr, [](lv_event_t*) {
    sheet_close();
    ui::emoji_picker([](const char* e, void*) {
      if (!e) return;
      ui::focus(g_ta);
      lv_textarea_add_text(g_ta, e);
    }, nullptr);
  }, nullptr);
  ui::section(body, "RÉPONSES RAPIDES");
  for (const char* q : QUICK) ui::row(body, nullptr, q, nullptr, nullptr, quick_insert, (void*)q);
  sheet_finish(body, first);
}

static void clear_reply() {
  g_reply_prefix[0] = 0;
  if (g_reply_bar) { lv_obj_delete(g_reply_bar); g_reply_bar = nullptr; g_reply_x = nullptr; regroup(); }
}

static void show_reply_bar() {
  g_reply_bar = lv_obj_create(lv_obj_get_parent(g_bar));
  lv_obj_remove_style_all(g_reply_bar);
  lv_obj_set_size(g_reply_bar, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(g_reply_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g_reply_bar, ui::color::surface, 0);
  lv_obj_set_style_pad_hor(g_reply_bar, 8, 0);
  lv_obj_set_style_pad_ver(g_reply_bar, 3, 0);
  lv_obj_set_flex_flow(g_reply_bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_reply_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(g_reply_bar, 8, 0);
  lv_obj_move_to_index(g_reply_bar, lv_obj_get_index(g_bar));
  lv_obj_t* col = lv_obj_create(g_reply_bar);
  lv_obj_remove_style_all(col);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_border_side(col, LV_BORDER_SIDE_LEFT, 0);
  lv_obj_set_style_border_width(col, 2, 0);
  lv_obj_set_style_border_color(col, ui::color::accent, 0);
  lv_obj_set_style_pad_left(col, 6, 0);
  int line = lv_font_get_line_height(ui::font_small);
  lv_obj_t* a = small(col, g_reply_who, ui::color::accent);
  lv_obj_set_size(a, lv_pct(100), line);
  lv_label_set_long_mode(a, LV_LABEL_LONG_DOT);
  lv_obj_t* s = small(col, g_reply_pv, ui::color::text_dim);
  lv_obj_set_size(s, lv_pct(100), line);
  lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
  g_reply_x = icon_button(g_reply_bar, LV_SYMBOL_CLOSE, [](lv_event_t*) { clear_reply(); update_counter(); ui::focus(g_ta); }, nullptr);
  lv_obj_set_size(g_reply_x, 28, 28);
}

static void start_reply(const Msg& m) {
  clear_reply();
  bool own = m.flags & msgstore::F_OUT;
  const char* name = g_channel || (g_room && !own) ? m.sender : (own ? g_me : g_conv->name);
  msg::Reply rp;
  const char* quoted = msg::parse_reply(m.text, rp) ? rp.body : m.text;
  if (msg::build_reply_prefix(g_reply_prefix, sizeof g_reply_prefix, name, quoted) < 0) { g_reply_prefix[0] = 0; return; }
  snprintf(g_reply_who, sizeof g_reply_who, "Réponse à %s", own ? "vous-même" : name);
  msgstore::make_preview(g_reply_pv, sizeof g_reply_pv, false, false, nullptr, quoted);
  show_reply_bar();
  regroup();
  ui::focus(g_ta);
  update_counter();
}

// ---------------------------------------------------------------- message actions
static uint32_t g_action_id;
static const char* const REACT[] = {"\U0001F44D", "❤️", "\U0001F602", "\U0001F389", "\U0001F44F", "\U0001F525"};

static void react_cb(lv_event_t* e) {
  Msg* m = find(g_action_id);
  ui::emoji_used((const char*)lv_event_get_user_data(e));
  sheet_close();
  if (m) react(g_conv, *m, (const char*)lv_event_get_user_data(e));
}
static void reply_cb(lv_event_t*) {
  Msg* m = find(g_action_id);
  sheet_close();
  if (m) start_reply(*m);
}
static void mention_cb(lv_event_t*) {
  Msg* m = find(g_action_id);
  sheet_close();
  if (!m) return;
  char t[40];
  snprintf(t, sizeof t, "@[%s] ", m->sender);
  ui::focus(g_ta);
  lv_textarea_add_text(g_ta, t);
}
static void retry_cb(lv_event_t*) {
  sheet_close();
  retry(g_conv, g_action_id);
}
static uint8_t g_same_keys[4][32];
static void open_private(const uint8_t* key) {
  mesh_api::Contact ct;
  if (mesh_api::contact_find(key, 32, ct)) open_chat(msgstore::add_dm(ct.pub_key, ct.name));
}
static void private_cb(lv_event_t*) {
  Msg* m = find(g_action_id);
  sheet_close();
  if (!m) return;
  mesh_api::Contact ct;
  char labels[4][48];
  ui::MenuItem items[4];
  int n = 0;
  for (int i = 0; n < 4 && mesh_api::contact_at(i, ct); i++) {
    if (ct.type != mesh_api::TYPE_CHAT || strcmp(ct.name, m->sender)) continue;
    memcpy(g_same_keys[n], ct.pub_key, 32);
    snprintf(labels[n], sizeof labels[n], "%.30s · %02x%02x %02x%02x", ct.name, ct.pub_key[0], ct.pub_key[1], ct.pub_key[2], ct.pub_key[3]);
    items[n] = {ui::icon::USER, labels[n], false};
    n++;
  }
  if (n == 1) open_private(g_same_keys[0]);
  else if (n > 1) ui::menu("Plusieurs contacts portent ce nom", items, n, [](int i, void*) { if (i >= 0) open_private(g_same_keys[i]); }, nullptr);
  else ui::toast("Ce contact n’est pas encore connu de votre nœud", ui::Toast::Warn);
}

// A link as a QR code to open on a phone: the T-Deck has no browser. Back closes it.
static char g_qr_url[msg::MAX_URL + 1];

static void open_qr() {
  lv_obj_t* s = sheet_open_full();
  lv_obj_set_style_pad_all(s, 8, 0);
  lv_obj_set_style_pad_column(s, 10, 0);
  lv_obj_set_flex_flow(s, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(s, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  int len = (int)strlen(g_qr_url);
  int mod = msg::qr_modules(len) + 4;   // 2 light modules each side: the quiet zone scanners need
  int px = 176 / mod;                   // whole pixels per module, at least 3, text column ~120 px
  lv_obj_t* frame = lv_obj_create(s);
  lv_obj_remove_style_all(frame);
  lv_obj_set_size(frame, mod * px, mod * px);
  lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(frame, ui::color::paper, 0);
  lv_obj_set_style_radius(frame, 6, 0);
  lv_obj_remove_flag(frame, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* q = lv_qrcode_create(frame);
  lv_qrcode_set_size(q, (mod - 4) * px);   // exact: lv_qrcode then keeps the smallest version, larger modules
  lv_qrcode_set_dark_color(q, lv_color_black());
  lv_qrcode_set_light_color(q, ui::color::paper);
  lv_qrcode_update(q, g_qr_url, (uint32_t)len);
  lv_obj_center(q);

  lv_obj_t* side = lv_obj_create(s);
  lv_obj_remove_style_all(side);
  lv_obj_set_flex_grow(side, 1);
  lv_obj_set_height(side, lv_pct(100));
  lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(side, 6, 0);
  lv_obj_remove_flag(side, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* t = lv_label_create(side);
  lv_label_set_text(t, strncmp(g_qr_url, "meshcore://", 11) ? "Scannez avec l’appareil photo du téléphone"
                                                             : "Scannez avec l’app MeshCore du téléphone");
  lv_obj_set_width(t, lv_pct(100));
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_t* u = lv_label_create(side);   // takes what is left; a very long link ends in "…" (Copier has it all)
  lv_label_set_text(u, g_qr_url);
  lv_obj_set_width(u, lv_pct(100));
  lv_obj_set_flex_grow(u, 1);
  lv_label_set_long_mode(u, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_font(u, ui::font_mono, 0);
  lv_obj_set_style_text_color(u, ui::color::accent, 0);
  lv_obj_set_style_text_line_space(u, 3, 0);
  lv_obj_t* bar = lv_obj_create(side);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(bar, 6, 0);
  lv_obj_add_flag(bar, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // focus rings
  lv_obj_t* copy = ui::button(bar, "Copier", true, [](lv_event_t*) {
    ui::clipboard_set(g_qr_url);
    sheet_close();
    ui::toast("Lien copié", ui::Toast::Ok);
  }, nullptr);
  lv_obj_set_flex_grow(copy, 1);
  ui::button(bar, LV_SYMBOL_CLOSE, false, [](lv_event_t*) { sheet_close(); }, nullptr);
  sheet_finish(s, copy);
}

// i-th link of the sheet's message (a quote reply's own body only), as QR target.
static bool action_url(int i, char* out, size_t cap) {
  Msg* m = find(g_action_id);
  if (!m) return false;
  msg::Reply rp;
  const char* txt = msg::parse_reply(m->text, rp) ? rp.body : m->text;
  msg::Link lk[MAX_LINKS];
  if (i >= msg::find_links(txt, lk, MAX_LINKS)) return false;
  msg::link_url(txt, lk[i], out, cap);
  return true;
}
static void link_cb(lv_event_t* e) {
  bool ok = action_url((int)(intptr_t)lv_event_get_user_data(e), g_qr_url, sizeof g_qr_url);
  sheet_close();
  if (ok) open_qr();
}
static void join_cb(lv_event_t* e) {
  char url[msg::MAX_URL + 1];
  bool ok = action_url((int)(intptr_t)lv_event_get_user_data(e), url, sizeof url);
  sheet_close();
  if (ok) join_link(url);
}
static double g_lat, g_lon;   // coordinates found in the sheet's message
static void map_cb(lv_event_t*) {
  sheet_close();
  leave_for_map(g_lat, g_lon);
}

static void open_actions(uint32_t id) {
  Msg* m = find(id);
  if (!m) return;
  bool own = m->flags & msgstore::F_OUT;
  if (own && msgstore::state_of(m->flags) == msgstore::ST_FAILED) {   // the bubble says "toucher pour réessayer"
    retry(g_conv, id);
    return;
  }
  g_action_id = id;
  char title[96], t[8], snr[16];
  format_clock(m->ts, t, sizeof t);
  snprintf(snr, sizeof snr, "%.1f", m->snr4 / 4.0);
  if (char* dot = strchr(snr, '.')) *dot = ',';
  if (own) snprintf(title, sizeof title, "Vous · %s", t);
  else if (m->hops == 0xFF) snprintf(title, sizeof title, "%s · %s", g_channel || g_room ? m->sender : g_conv->name, t);
  else if (m->hops == 0) snprintf(title, sizeof title, "%s · %s · direct · SNR %s dB", g_channel || g_room ? m->sender : g_conv->name, t, snr);
  else snprintf(title, sizeof title, "%s · %s · %u saut%s · SNR %s dB", g_channel || g_room ? m->sender : g_conv->name, t,
                m->hops, m->hops > 1 ? "s" : "", snr);
  lv_obj_t* body = sheet_open(title);
  lv_obj_t* row = lv_obj_create(body);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_t* first = nullptr;
  for (const char* e : REACT) {
    lv_obj_t* b = lv_button_create(row);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 44, 34);
    lv_obj_set_style_radius(b, 17, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, ui::color::surface2, 0);
    yellow_key(b);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, e);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, react_cb, LV_EVENT_CLICKED, (void*)e);
    lv_group_add_obj(ui::group(), b);
    if (!first) first = b;
  }
  msg::Reply rp;
  const char* txt = msg::parse_reply(m->text, rp) ? rp.body : m->text;
  msg::Link lk[MAX_LINKS];
  int nl = msg::find_links(txt, lk, MAX_LINKS);
  lv_obj_t* link_row = nullptr;   // a message with a link is most likely opened for it: focus lands there
  for (int i = 0; i < nl; i++) {
    char url[msg::MAX_URL + 1], name[56];
    msg::link_url(txt, lk[i], url, sizeof url);
    msg::MeshLink ml;
    if (msg::parse_mesh_link(url, ml)) {
      snprintf(name, sizeof name, "%s %s", ml.channel ? "Rejoindre" : "Ajouter", ml.name);
      lv_obj_t* j = ui::row(body, LV_SYMBOL_PLUS, name, ml.channel ? "Canal reçu par lien" : "Contact reçu par lien", nullptr, join_cb, (void*)(intptr_t)i);
      if (!link_row) link_row = j;
    }
    char sh[48];
    msg::link_short(txt, lk[i], sh, sizeof sh, 40);
    lv_obj_t* r = ui::row(body, ui::icon::QR, "Ouvrir sur le téléphone", sh, nullptr, link_cb, (void*)(intptr_t)i);
    if (!link_row) link_row = r;
  }
  if (msg::find_coords(txt, g_lat, g_lon)) {
    char at[32];
    snprintf(at, sizeof at, "%.5f, %.5f", g_lat, g_lon);
    lv_obj_t* r = ui::row(body, LV_SYMBOL_GPS, "Voir sur la carte", at, nullptr, map_cb, nullptr);
    if (!link_row) link_row = r;
  }
  ui::row(body, LV_SYMBOL_LEFT, "Répondre", nullptr, nullptr, reply_cb, nullptr);
  ui::row(body, LV_SYMBOL_COPY, "Copier le texte", nullptr, nullptr, [](lv_event_t*) {
    Msg* m = find(g_action_id);
    sheet_close();
    if (!m) return;
    msg::Reply rp;   // a quote reply copies only what was written
    ui::clipboard_set(msg::parse_reply(m->text, rp) ? rp.body : m->text);
    ui::toast("Texte copié", ui::Toast::Ok);
  }, nullptr);
  if ((g_channel || g_room) && !own && m->sender[0]) {
    char t2[48];
    snprintf(t2, sizeof t2, "Mentionner %s", m->sender);
    ui::row(body, "@", t2, nullptr, nullptr, mention_cb, nullptr);
    ui::row(body, LV_SYMBOL_ENVELOPE, "Écrire en privé", nullptr, nullptr, private_cb, nullptr);
  }
  if (const msg::Heard* h = own ? heard_of(g_conv, id) : nullptr) {
    char sec[40];
    snprintf(sec, sizeof sec, "Entendu par · %u écho%s", h->repeats, h->repeats > 1 ? "s" : "");
    ui::section(body, sec);
    for (int i = 0; i < h->n; i++) {
      const msg::Relay& r = h->r[i];
      char name[40], detail[40];
      mesh_api::Contact ct;
      if (mesh_api::contact_find(r.id, r.id_len, ct)) snprintf(name, sizeof name, "%s", ct.name);
      else {
        int k = snprintf(name, sizeof name, "Relais ");   // as the wardrive names an unknown one
        for (int j = 0; j < r.id_len; j++) k += snprintf(name + k, sizeof name - k, "%02X", r.id[j]);
      }
      if (r.direct) {
        snprintf(detail, sizeof detail, "SNR %.1f dB", r.snr4 / 4.0);
        if (char* dot = strchr(detail, '.')) *dot = ',';
      } else {
        snprintf(detail, sizeof detail, "écho à %u saut%s de vous", r.hops, r.hops > 1 ? "s" : "");
      }
      ui::row(body, LV_SYMBOL_WIFI, name, detail, nullptr, nullptr, nullptr);
    }
    if (!h->n) ui::row(body, LV_SYMBOL_WIFI, "Relayé", "Répéteur non identifié", nullptr, nullptr, nullptr);
  }
  if (own && msgstore::state_of(m->flags) == msgstore::ST_SENDING && !is_pending(id))
    ui::row(body, LV_SYMBOL_REFRESH, "Renvoyer", "Pas d’accusé de réception reçu", nullptr, retry_cb, nullptr);
  sheet_finish(body, link_row ? link_row : first);
}

// ---------------------------------------------------------------- screen
static lv_obj_t* make_empty() {
  char hint_text[96];
  snprintf(hint_text, sizeof hint_text, g_channel ? "Écrivez le premier : il partira sur %s." : "Écrivez le premier message à %s.",
           g_conv->name);
  return ui::empty_state(g_scroll, g_channel ? "#" : LV_SYMBOL_ENVELOPE, "Aucun message pour l’instant", hint_text);
}

void build_chat(lv_obj_t* root) {
  if (!g_conv) { show(View::List); return; }
  my_name(g_me, sizeof g_me);
  g_channel = g_conv->kind == msgstore::CH;
  g_room = is_room(g_conv);
  g_chat_conv = g_conv;
  g_reply_prefix[0] = 0;
  g_reply_bar = g_reply_x = g_more = g_empty = g_gear = nullptr;
  mark_read(g_conv);
  if (!g_msgs) g_msgs = (Msg*)malloc(sizeof(Msg) * CAP);
  g_n = g_msgs ? msgstore::load(g_conv, g_msgs, msgstore::KEEP) : 0;

  char right[32] = "";
  if (!g_channel) {
    mesh_api::Contact ct;
    if (mesh_api::contact_find(g_conv->key, 32, ct)) {
      if (ct.path_len < 0) snprintf(right, sizeof right, "chemin inconnu");
      else if (ct.path_len == 0) snprintf(right, sizeof right, "direct");
      else snprintf(right, sizeof right, "%d saut%s", ct.path_len, ct.path_len > 1 ? "s" : "");
    } else {
      snprintf(right, sizeof right, "hors contacts");
    }
  } else if (g_conv->notify == msgstore::NOTIFY_MUTE) {
    snprintf(right, sizeof right, LV_SYMBOL_MUTE);
  } else if (g_conv->scope_mode == msgstore::SCOPE_REGION && g_conv->scope[0]) {
    snprintf(right, sizeof right, "#%s", g_conv->scope);
  }
  lv_obj_t* h = ui::header(root, g_conv->name, right[0] ? right : nullptr);
  g_gear = icon_button(h, LV_SYMBOL_SETTINGS, [](lv_event_t*) { show(View::Settings); }, nullptr);

  g_scroll = lv_obj_create(root);
  lv_obj_remove_style_all(g_scroll);
  lv_obj_set_width(g_scroll, lv_pct(100));
  lv_obj_set_flex_grow(g_scroll, 1);
  lv_obj_set_flex_flow(g_scroll, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_hor(g_scroll, 8, 0);
  lv_obj_set_style_pad_ver(g_scroll, 6, 0);
  lv_obj_set_style_pad_row(g_scroll, 6, 0);
  lv_obj_set_scrollbar_mode(g_scroll, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_scroll_dir(g_scroll, LV_DIR_VER);

  lv_obj_t* spacer = lv_obj_create(g_scroll);   // grows when the chat is short: messages sit on the composer
  lv_obj_remove_style_all(spacer);
  lv_obj_set_width(spacer, 1);
  lv_obj_set_flex_grow(spacer, g_n ? 1 : 0);   // an empty chat keeps its empty state near the top
  lv_obj_remove_flag(spacer, LV_OBJ_FLAG_CLICKABLE);
  g_from = g_n > PAGE ? g_n - PAGE : 0;
  uint32_t jump = g_jump_id;
  g_jump_id = 0;
  for (int i = 0; jump && i < g_from; i++) if (g_msgs[i].id == jump) g_from = i;   // render down from it
  if (g_n == 0) g_empty = make_empty();
  render_page(g_from, g_n, nullptr);
  make_more();

  g_bar = lv_obj_create(root);
  lv_obj_remove_style_all(g_bar);
  lv_obj_set_size(g_bar, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(g_bar, 6, 0);
  lv_obj_set_style_pad_ver(g_bar, 4, 0);
  lv_obj_set_style_pad_column(g_bar, 6, 0);
  lv_obj_set_style_border_side(g_bar, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(g_bar, 1, 0);
  lv_obj_set_style_border_color(g_bar, ui::color::line, 0);
  lv_obj_set_flex_flow(g_bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(g_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);

  g_ta = ui::textarea(g_bar, "", false);
  lv_textarea_set_placeholder_text(g_ta, "Écrire un message");   // the header says where it goes
  lv_obj_set_width(g_ta, 10);
  lv_obj_set_flex_grow(g_ta, 1);
  lv_obj_set_height(g_ta, LV_SIZE_CONTENT);
  lv_obj_set_style_max_height(g_ta, 62, 0);
  lv_obj_set_style_pad_ver(g_ta, 5, 0);
  lv_obj_set_style_pad_hor(g_ta, 8, 0);
  lv_obj_set_style_radius(g_ta, 14, 0);
  lv_obj_add_event_cb(g_ta, ta_insert, LV_EVENT_INSERT, nullptr);
  lv_obj_add_event_cb(g_ta, ta_changed, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_set_scrollbar_mode(g_ta, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_outline_width(g_ta, 0, LV_STATE_FOCUS_KEY);   // the accent border already shows focus

  g_count = small(g_bar, "", ui::color::text_faint);
  lv_obj_set_style_pad_bottom(g_count, 7, 0);
  g_plus = icon_button(g_bar, LV_SYMBOL_PLUS, open_insert, nullptr);
  g_send = icon_button(g_bar, ui::icon::SEND, send_cb, nullptr);
  lv_obj_set_style_radius(g_send, LV_RADIUS_CIRCLE, 0);
  // the textarea goes first so the plus and send buttons sit on its right
  lv_obj_move_to_index(g_count, 1);
  update_counter();
  if (Draft* d = find_draft(g_conv)) {
    snprintf(g_reply_prefix, sizeof g_reply_prefix, "%s", d->reply);
    snprintf(g_reply_who, sizeof g_reply_who, "%s", d->who);
    snprintf(g_reply_pv, sizeof g_reply_pv, "%s", d->pv);
    if (g_reply_prefix[0]) show_reply_bar();
    lv_textarea_set_text(g_ta, d->text);
    update_counter();
  }
  regroup();
  scroll_bottom();
  ui::focus(g_ta);
  for (uint32_t i = 0; jump && i < lv_obj_get_child_count(g_scroll); i++) {   // a search hit: show and focus it
    lv_obj_t* w = lv_obj_get_child(g_scroll, (int32_t)i);
    if ((uint32_t)(uintptr_t)lv_obj_get_user_data(w) != jump) continue;
    lv_obj_scroll_to_view(w, LV_ANIM_OFF);
    lv_group_focus_obj(bubble_of(w));
    break;
  }
}

// Deletes the oldest rendered bubble, and its day separator once nothing of that day is left.
static void drop_oldest() {
  int32_t start = g_more ? lv_obj_get_index(g_more) + 1 : 1;   // after the spacer and "more"
  int32_t i = start;
  lv_obj_t* c;
  while ((c = lv_obj_get_child(g_scroll, i)) && !lv_obj_get_user_data(c)) i++;
  if (!c) return;
  lv_obj_delete(c);
  g_from++;
  lv_obj_t* next = lv_obj_get_child(g_scroll, i);
  if (i > start && (!next || !lv_obj_get_user_data(next))) lv_obj_delete(lv_obj_get_child(g_scroll, i - 1));
  if (!g_more) make_more();
}

void chat_add(const Msg& m) {
  if (!g_msgs || !g_scroll) return;
  // LVGL objects live in internal RAM: a chat left open on a busy channel must not grow forever.
  // Runs before the CAP shift below so the dropped message is never still on screen.
  if (g_n - g_from >= MAX_RENDERED) drop_oldest();
  if (g_n == CAP) { memmove(g_msgs, g_msgs + 1, sizeof(Msg) * (CAP - 1)); g_n--; if (g_from) g_from--; }
  g_msgs[g_n++] = m;
  if (g_empty) { lv_obj_delete(g_empty); g_empty = nullptr; lv_obj_set_flex_grow(lv_obj_get_child(g_scroll, 0), 1); }
  bool at_bottom = lv_obj_get_scroll_bottom(g_scroll) < 24;
  if (g_n == 1 || !same_day(g_msgs[g_n - 2].ts, m.ts)) day_sep(g_scroll, m.ts);
  make_bubble(g_scroll, m, continues(g_n - 1));
  regroup();
  if (at_bottom || (m.flags & msgstore::F_OUT)) scroll_bottom();
}

void chat_update(uint32_t id) {
  if (!g_scroll) return;
  Msg* m = find(id);
  if (!m) return;
  for (uint32_t i = 0; i < lv_obj_get_child_count(g_scroll); i++) {
    lv_obj_t* w = lv_obj_get_child(g_scroll, (int32_t)i);
    if ((uint32_t)(uintptr_t)lv_obj_get_user_data(w) != id) continue;
    bool had_focus = lv_group_get_focused(ui::group()) == bubble_of(w);
    lv_obj_t* nw = make_bubble(g_scroll, *m, continues((int)(m - g_msgs)));
    lv_obj_move_to_index(nw, (int32_t)i);
    lv_obj_delete(w);
    regroup();
    if (had_focus) lv_group_focus_obj(bubble_of(nw));
    return;
  }
}

void chat_set_state(uint32_t id, uint8_t st) {
  Msg* m = find(id);
  if (m) m->flags = msgstore::with_state(m->flags, st);
  chat_update(id);
}

bool chat_react(bool mine, const char* raw) {
  if (!g_msgs) return false;
  int i = msgstore::apply_reaction(g_msgs, g_n, g_channel, mine, raw);
  if (i < 0) return false;
  chat_update(g_msgs[i].id);
  return true;
}

bool chat_on_back() {
  if (g_reply_bar) { clear_reply(); update_counter(); return true; }
  return false;
}

void chat_destroy() {
  sheet_close();
  if (g_ta && g_chat_conv && g_chat_conv->kind) draft_save(g_chat_conv, lv_textarea_get_text(g_ta));
  free(g_msgs);
  g_msgs = nullptr;
  g_n = 0;
  g_scroll = g_more = g_empty = g_gear = g_bar = g_ta = g_plus = g_send = g_count = g_reply_bar = g_reply_x = nullptr;
  g_reply_prefix[0] = 0;
}
}  // namespace msgapp
