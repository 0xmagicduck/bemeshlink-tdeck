// Recently used emoji and the clipboard (ui.h).
#include <string.h>
#include <stdio.h>
#include "ui/ui.h"
#include "ui/emoji_text.h"
#include "core/settings.h"

namespace ui {

static constexpr int RECENT_MAX = 24;
static char g_recent[400];
static bool g_recent_loaded;

int emoji_recent(const char** out, int max) {
  if (!g_recent_loaded) { settings::get_str("emo_recent", g_recent, sizeof g_recent); g_recent_loaded = true; }
  static char split[sizeof g_recent];   // out points into this copy, valid until the next call
  memcpy(split, g_recent, sizeof split);
  int n = 0;
  for (char* p = strtok(split, " "); p && n < max; p = strtok(nullptr, " ")) out[n++] = p;
  return n;
}

void emoji_used(const char* emoji) {
  if (!emoji || !*emoji) return;
  if (!g_recent_loaded) { settings::get_str("emo_recent", g_recent, sizeof g_recent); g_recent_loaded = true; }
  emoji::recent_push(g_recent, sizeof g_recent, emoji, RECENT_MAX);
  settings::set_str("emo_recent", g_recent);
}

static char g_clip[512];

void clipboard_set(const char* text) { snprintf(g_clip, sizeof g_clip, "%s", text ? text : ""); }
const char* clipboard() { return g_clip; }

static lv_obj_t* focused_textarea() {
  lv_obj_t* f = lv_group_get_focused(group());
  return f && lv_obj_check_type(f, &lv_textarea_class) ? f : nullptr;
}

bool clipboard_copy_focused() {
  lv_obj_t* ta = focused_textarea();
  if (!ta) return false;
  const char* t = lv_textarea_get_text(ta);
  if (!*t) { toast("Rien à copier", Toast::Info); return true; }
  clipboard_set(t);
  toast("Texte copié", Toast::Ok);
  return true;
}

bool clipboard_paste_focused() {
  lv_obj_t* ta = focused_textarea();
  if (!ta) return false;
  if (!g_clip[0]) { toast("Le presse-papiers est vide", Toast::Info); return true; }
  lv_textarea_add_text(ta, g_clip);
  return true;
}
}  // namespace ui
