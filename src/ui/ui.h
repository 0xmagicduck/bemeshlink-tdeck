// Navigation, design tokens and shared widgets. Every screen is built from these so the whole
// firmware reads as one product. Change the look here (ui/theme.cpp), not in apps.
// Design rules, the grid and when to use which widget: docs/DESIGN.md.
#pragma once
#include <lvgl.h>
#include "app.h"

namespace ui {

// ---- screen geometry (landscape 320x240) ----
constexpr int W = 320, H = 240, STATUS_H = 20;
// 4 px grid. PAD is the screen edge inset every column of text aligns to.
constexpr int SP1 = 4, SP2 = 8, SP3 = 12, SP4 = 16, PAD = 12;
constexpr int HEADER_H = 32;   // app header
constexpr int ROW_H = 36;      // one-line row; rows with a detail line grow to 44
constexpr int TAP = 28;        // smallest touch target
constexpr int BAR_H = 40;      // bottom action bar

// ---- colour tokens ----
// Roles: bg = screen, surface/surface2 = raised (cards, inputs, keys), line = hairlines and borders,
// text > text_dim > text_faint = three levels of emphasis. accent (Belgian yellow) is only a fill under
// on_accent text (focus, badges) or a mark on black; danger only for "down" and errors.
namespace color {
extern lv_color_t bg, surface, surface2, line, text, text_dim, text_faint;
extern lv_color_t accent, on_accent, ok, warn, danger, info;
extern const lv_color_t paper;   // white in every theme: QR codes (scanners need dark on light)
}
// ---- theme (ui/palette.h has the values) ----
namespace theme {
int accent();                          // index in palette::ACCENTS
int canvas();                          // index in palette::CANVASES
void set(int accent, int canvas);      // saves and applies at once; rebuild the current page after it
void force_dark(bool on);              // the map draws dark tiles whatever the canvas
int generation();                      // bumps on every change: static styles compare it
}
// ---- type (Archivo; mono B612 Mono; every text font falls back to colour Noto emoji, emoji_font.cpp) ----
extern const lv_font_t* font_small;   // 12 px: captions, status bar, details
extern const lv_font_t* font_body;    // 14 px: lists, messages
extern const lv_font_t* font_title;   // 18 px: headers
extern const lv_font_t* font_display; // 28 px: big numbers
extern const lv_font_t* font_mono;    // 12 px: keys, hex, frequencies
extern const lv_font_t* font_small_strong;   // 12 px bold: section labels, badges, chips
extern const lv_font_t* font_body_strong;    // 14 px semibold: row titles that must lead, names
extern const lv_font_t* font_hero;           // 56 px: the home clock (digits, : . - + % ° only)
extern const lv_font_t* font_emoji;          // 20 px emoji (picker, big reactions)

// ---- icons: FontAwesome 5 glyphs baked into every text font, next to LV_SYMBOL_* ----
namespace icon {
constexpr const char* USER = "";       constexpr const char* USERS = "";
constexpr const char* USER_PLUS = "";  constexpr const char* CHAT = "";
constexpr const char* CHATS = "";      constexpr const char* SEND = "";
constexpr const char* DISH = "";       constexpr const char* TOWER = "";   // repeater
constexpr const char* SATELLITE = "";  constexpr const char* PIN = "";
constexpr const char* ROUTE = "";      constexpr const char* COMPASS = "";
constexpr const char* LOCATION = "";   constexpr const char* CROSSHAIRS = "";
constexpr const char* LOCK = "";       constexpr const char* UNLOCK = "";
constexpr const char* MOON = "";       constexpr const char* SUN = "";
constexpr const char* SIGNAL = "";     constexpr const char* HASH = "";
constexpr const char* AT = "";         constexpr const char* BELL = "";
constexpr const char* STAR = "";       constexpr const char* KEY = "";
constexpr const char* SYNC = "";       constexpr const char* SLIDERS = "";
constexpr const char* GRAPH = "";      constexpr const char* QR = "";
constexpr const char* SEARCH = "";     constexpr const char* SMILE = "";
constexpr const char* CAR = "";        constexpr const char* WALK = "";
constexpr const char* INFO = "";       constexpr const char* QUESTION = "";
constexpr const char* CLOCK = "";      constexpr const char* HISTORY = "";
constexpr const char* CLOUD = "";      constexpr const char* HEART = "";
constexpr const char* REPLY = "";      constexpr const char* MORE = "";
constexpr const char* MORE_V = "";     constexpr const char* CHIP = "";
constexpr const char* GLOBE = "";      constexpr const char* LINK = "";
constexpr const char* BOLT = "";       constexpr const char* THERMO = "";
constexpr const char* RSS = "";        constexpr const char* SHIELD = "";
constexpr const char* BAN = "";        constexpr const char* CHECK_CIRCLE = "";
constexpr const char* X_CIRCLE = "";   constexpr const char* FLAG = "";
constexpr const char* CHART = "";      constexpr const char* INBOX = "";
}  // namespace icon

// ---- navigation ----
void begin();                       // after lv_init and the display/input drivers
void open(const char* app_id);
// Opens an app with an argument it reads in create() via open_arg() (copied, <= 95 chars).
// Conventions: messages "dm:<64 hex pub key>" or "ch:<channel slot>"; nodes "key:<64 hex>";
// map "at:<lat>,<lon>" or "wardrive" (trail layer on, framed).
void open(const char* app_id, const char* arg);
const char* open_arg();             // "" when opened without an argument
bool came_back();                   // create() runs because the user went back to the app
void back();                        // app's on_back first, then previous screen
void home();
App* current();
void loop();                        // bg_loop of every app + status bar refresh
lv_group_t* group();                // focus group bound to keyboard + trackball
void focus(lv_obj_t* obj);          // add to the group and focus
void scroll_focused_into_view(lv_group_t* grp);   // focus_cb for an app's own group: keeps the focus visible

// ---- layout ----
// Header row with back chevron, title and optional right-hand text; returns the header.
lv_obj_t* header(lv_obj_t* root, const char* title, const char* right = nullptr);
// Replaces the header's right-hand text (creates it if the header had none).
void header_set_right(lv_obj_t* header, const char* right);
// Scrollable column filling the rest of root. Rows span its full width.
lv_obj_t* column(lv_obj_t* root);
// Padded column for prose, cards and forms (PAD inset, 8 px gaps).
lv_obj_t* page(lv_obj_t* root);
// Read-only scrolling page (long text, details with nothing to click): one focus stop; trackball
// up/down scroll it by a few lines and leave it at either end. Its scrollbar turns yellow when focused.
// Padded like page(); controls created after it come after it in the focus order.
lv_obj_t* reader(lv_obj_t* root);
// Bottom action bar (hairline on top, buttons right-aligned). Create it after the column so it stays
// at the bottom; put ui::button()s in it. hint: optional left-aligned key hint ("Entrée : envoyer").
lv_obj_t* action_bar(lv_obj_t* root, const char* hint = nullptr);

// ---- rows and lists ----
// For rows an app builds itself: the yellow fill of the kit while focused. Call once the children exist;
// labels that set their own colour need paint_label() to turn black with it.
void solid_focus(lv_obj_t* obj);
void paint_label(lv_obj_t* label, lv_opa_t focus_opa);
// Focusable row: icon, title, detail line, right-hand value. Returns the row (user data = user).
// Focus paints the row yellow with black text; children created by the kit follow automatically.
lv_obj_t* row(lv_obj_t* list, const char* icon, const char* title, const char* detail,
              const char* value, lv_event_cb_t on_click, void* user);
// Live updates of a row made by row()/row_nav(); nullptr or "" hides the part.
void row_set_title(lv_obj_t* row, const char* title);
void row_set_detail(lv_obj_t* row, const char* detail);
void row_set_value(lv_obj_t* row, const char* value);
// row() with a trailing chevron: it opens something.
lv_obj_t* row_nav(lv_obj_t* list, const char* icon, const char* title, const char* detail,
                  const char* value, lv_event_cb_t on_click, void* user);
// row() with a leading avatar (initials, stable colour per name) instead of an icon.
lv_obj_t* row_avatar(lv_obj_t* list, const char* name, const char* detail, const char* value,
                     lv_event_cb_t on_click, void* user);
// row() with a trailing switch; clicking the row flips it. Returns the switch (VALUE_CHANGED -> cb).
lv_obj_t* row_switch(lv_obj_t* list, const char* icon, const char* title, const char* detail, bool on,
                     lv_event_cb_t cb, void* user);
// Read-only key / value line (not focusable). Returns the value label for updates.
lv_obj_t* kv_row(lv_obj_t* list, const char* key, const char* value);
lv_obj_t* section(lv_obj_t* list, const char* title);   // small caps divider (title is uppercased)

// ---- controls ----
// primary: white fill (one per screen). Every focused control turns yellow: yellow = where you are.
lv_obj_t* button(lv_obj_t* parent, const char* label, bool primary, lv_event_cb_t cb, void* user);
// Button variants: an icon-only square (TAP x TAP), and a destructive (red text) button.
lv_obj_t* icon_button(lv_obj_t* parent, const char* icon, lv_event_cb_t cb, void* user);
lv_obj_t* danger_button(lv_obj_t* parent, const char* label, lv_event_cb_t cb, void* user);
lv_obj_t* card(lv_obj_t* parent);
// Big figure with a caption under it; returns the value label for later updates.
lv_obj_t* stat(lv_obj_t* parent, const char* caption, const char* value);
lv_obj_t* textarea(lv_obj_t* parent, const char* placeholder, bool one_line);
lv_obj_t* toggle(lv_obj_t* parent, const char* label, bool on, lv_event_cb_t cb, void* user);
lv_obj_t* empty_state(lv_obj_t* parent, const char* icon, const char* title, const char* hint);

// Segmented tabs: one focus stop; Enter or trackball right moves to the next segment, tap picks one.
// cb gets LV_EVENT_VALUE_CHANGED on the returned object; read tabs_active().
lv_obj_t* tabs(lv_obj_t* parent, const char* const* labels, int count, int active, lv_event_cb_t cb,
               void* user);
int tabs_active(lv_obj_t* tabs);
void tabs_set(lv_obj_t* tabs, int index);   // no event

enum class Tone { Neutral, Accent, Ok, Warn, Danger, Info };
// Small rounded label: status, tag, filter. Accent = yellow fill (new, live); others = tinted text.
lv_obj_t* chip(lv_obj_t* parent, const char* text, Tone tone = Tone::Neutral);
// Count pill (yellow, "99+" above 99); hidden at 0. count_badge_set() updates it.
lv_obj_t* count_badge(lv_obj_t* parent, int count);
void count_badge_set(lv_obj_t* badge, int count);

// Thin progress bar 0-100 (lv_bar: update with lv_bar_set_value(bar, v, LV_ANIM_OFF)).
lv_obj_t* progress(lv_obj_t* parent, int value);
// Small yellow spinner; and a centred loading state (spinner + text) for a whole area.
lv_obj_t* spinner(lv_obj_t* parent, int size = 20);
lv_obj_t* loading(lv_obj_t* parent, const char* text);

// Number stepper row: title, value, [-] [+] (each a focus stop; hold Enter to repeat).
// fmt formats the value, e.g. "%d dBm". cb gets LV_EVENT_VALUE_CHANGED on the returned row.
// with_bar draws a thin bar under the row showing value between min and max (slider look).
lv_obj_t* stepper(lv_obj_t* list, const char* title, int value, int min, int max, int step,
                  const char* fmt, lv_event_cb_t cb, void* user, bool with_bar = false);
int stepper_value(lv_obj_t* stepper);
void stepper_set(lv_obj_t* stepper, int value);   // no event

// Multi-line message composer: grows from 1 to max_lines, Enter sends (trackball click too),
// emoji button opens the picker, a byte counter appears near max_bytes. on_send gets the text
// (UTF-8); return true to clear the field. Returns the textarea.
typedef bool (*SendFn)(const char* text, void* user);
lv_obj_t* composer(lv_obj_t* parent, const char* placeholder, int max_lines, int max_bytes, SendFn on_send,
                   void* user);

// ---- glyphs ----
// Signal strength, 4 bars (0-4; -1 = no signal, drawn hollow).
lv_obj_t* signal_glyph(lv_obj_t* parent, int bars);
void signal_glyph_set(lv_obj_t* glyph, int bars);
int snr_bars(float snr_db);      // LoRa SNR -> 0-4
int rssi_bars(int rssi_dbm);     // Wi-Fi RSSI -> 0-4
// Battery outline with fill; red at 10 % and below, bolt while charging.
lv_obj_t* battery_glyph(lv_obj_t* parent);
void battery_glyph_set(lv_obj_t* glyph, int percent, bool charging);
// The colour of a person or channel, the same everywhere (avatars, sender names).
lv_color_t avatar_color(const char* name);
// Initials in a circle, colour stable per name (same name = same colour everywhere).
lv_obj_t* avatar(lv_obj_t* parent, const char* name, int size = 28);
// The Chirp mark (one wrapped LoRa up-chirp) at size x size px.
lv_obj_t* chirp_mark(lv_obj_t* parent, int size, bool on_black = true);
// QR code with its quiet zone, dark on light (scanners need it). size = full square incl. margin.
lv_obj_t* qr(lv_obj_t* parent, const char* text, int size);

// ---- overlays ----
enum class Toast { Info, Ok, Warn, Error };
void toast(const char* text, Toast kind = Toast::Info);
// Modal question; cb gets true for confirm. Text is copied. danger paints the confirm button red.
void confirm(const char* title, const char* text, const char* yes, void (*cb)(bool yes, void* ctx), void* ctx,
             bool danger = false);
// Context menu / bottom sheet: trackball moves, Enter picks, back or a tap outside cancels.
// cb gets the item index, or -1 when cancelled. Texts are copied.
struct MenuItem { const char* icon; const char* label; bool danger; };
void menu(const char* title, const MenuItem* items, int count, void (*cb)(int index, void* ctx), void* ctx);
// Emoji grid (categories of tools/fonts/emoji.txt). cb gets the UTF-8 emoji, or nullptr when closed.
// Trackball: up/down move a row, right moves along (wrapping), Enter picks, left closes.
void emoji_picker(void (*cb)(const char* emoji, void* ctx), void* ctx);
// Recently used emoji, newest first (settings "emo_recent", 24 at most); emoji_used() records one.
int emoji_recent(const char** out, int max);
void emoji_used(const char* emoji);
// Long press on a key: the base character was just typed in the focused text field; accent_open()
// offers its variants (é è ê ë…, € £, [ { <…) in a row above the field and returns false when it has
// none. While open, accent_key() takes the keys (true = consumed): left/right/up/down move, Enter picks,
// Esc closes; any other key closes it and goes on as usual.
bool accent_open(uint32_t ch);
bool accent_key(uint32_t key);
// In-memory clipboard shared by every app (copy a message, paste in any text field). "" when empty.
void clipboard_set(const char* text);
const char* clipboard();
// Focused text field: copy its whole text / paste at the cursor. False when no text field has focus.
bool clipboard_copy_focused();
bool clipboard_paste_focused();
bool overlay_open();   // a dialog, menu or picker currently owns the input

// ---- status bar ----
void set_badge(const char* app_id, int count);   // unread counts on launcher tiles + bar
int badge(const char* app_id);
// A short live indicator in the bar (e.g. "WD 12" while wardriving); nullptr clears.
void set_activity(const char* app_id, const char* text);

// ---- input from the hardware layer ----
void key_event(uint32_t key);   // LV_KEY_* or a character, after the indev

// ---- text helpers (ui/text.cpp, no LVGL) ----
// UTF-8 uppercase for Latin-1 and Latin Extended-A (é -> É, œ -> Œ); writes at most len-1 bytes.
void upper_utf8(const char* in, char* out, int len);
// Up to two initials ("Jean Dupont" -> "JD", "relais-nord" -> "RN", "☀ Bob" -> "B"); out >= 9 bytes.
void initials(const char* name, char* out);
uint32_t name_hash(const char* name);   // FNV-1a, for stable colours
}  // namespace ui
