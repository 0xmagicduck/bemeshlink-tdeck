// Long-press accents (ui.h): a row of variants above the focused text field.
#include <string.h>
#include "ui/ui.h"

namespace ui {

// Base character -> variants, space separated. Only characters the text fonts carry (Latin-1,
// Latin Extended-A, dashes, quotes, €): the keyboard has no key for [ ] { } < > \ | ~ ^ = & %.
static const struct { char base; const char* list; } VARIANTS[] = {
    {'a', "à â ä á æ ã å"}, {'A', "À Â Ä Á Æ Ã Å"}, {'c', "ç ć č"}, {'C', "Ç Ć Č"},
    {'e', "é è ê ë € ę ě"}, {'E', "É È Ê Ë € Ę Ě"}, {'i', "î ï í ì"}, {'I', "Î Ï Í Ì"},
    {'o', "ô ö ó ò œ õ ø"}, {'O', "Ô Ö Ó Ò Œ Õ Ø"}, {'u', "ù û ü ú ů"}, {'U', "Ù Û Ü Ú Ů"},
    {'y', "ÿ ý"}, {'Y', "Ÿ Ý"}, {'n', "ñ ń ň"}, {'N', "Ñ Ń Ň"}, {'s', "ß š ś"}, {'S', "Š Ś"},
    {'z', "ž ż ź"}, {'Z', "Ž Ż Ź"}, {'l', "ł"}, {'L', "Ł"}, {'r', "ř"}, {'R', "Ř"}, {'g', "ğ"}, {'d', "đ"},
    {'$', "€ £ ¥ ¢"}, {'-', "– — ~ ^"}, {'+', "= ± ×"}, {'*', "× ÷ %"}, {'/', "\\ | ÷"},
    {'(', "[ { <"}, {')', "] } >"}, {'@', "& %"}, {'#', "% ^ &"}, {'?', "¿"}, {'!', "¡"},
    {'"', "« » “ ” „"}, {'\'', "’ ‘ ‚ `"}, {'.', "… • ·"}, {',', "¸ ;"}, {'0', "°"}, {'1', "¹ ½ ¼"},
    {'2', "²"}, {'3', "³ ¾"}, {'_', "— ¯"}, {':', "÷"},
};

static constexpr int MAX = 8;
static struct {
  lv_obj_t* panel;
  lv_obj_t* ta;
  char items[MAX][8];
  int n, sel;
} g;

static void paint() {
  for (int i = 0; i < g.n; i++) {
    lv_obj_t* c = lv_obj_get_child(g.panel, i);
    bool on = i == g.sel;
    lv_obj_set_style_bg_opa(c, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(lv_obj_get_child(c, 0), on ? color::on_accent : color::text, 0);
  }
}

static void close() {
  if (g.panel) lv_obj_delete(g.panel);
  g.panel = nullptr;
  g.ta = nullptr;
}

static void pick(int i) {
  lv_obj_t* ta = g.ta;
  char v[8];
  memcpy(v, g.items[i], sizeof v);
  close();
  if (!ta) return;
  lv_textarea_delete_char(ta);   // the base character typed on the press
  lv_textarea_add_text(ta, v);
}

static void item_cb(lv_event_t* e) { pick((int)(intptr_t)lv_event_get_user_data(e)); }

bool accent_open(uint32_t ch) {
  close();
  lv_obj_t* ta = lv_group_get_focused(group());
  if (!ta || !lv_obj_check_type(ta, &lv_textarea_class)) return false;
  const char* list = nullptr;
  for (auto& v : VARIANTS) if ((uint32_t)(uint8_t)v.base == ch) list = v.list;
  if (!list) return false;
  // the character before the cursor must be the one just typed (a filter may have refused it)
  const char* text = lv_textarea_get_text(ta);
  uint32_t pos = lv_textarea_get_cursor_pos(ta);
  if (pos == 0) return false;
  const uint8_t* p = (const uint8_t*)text;   // the code point just before the cursor
  uint32_t prev = 0;
  for (uint32_t k = 0; k < pos && *p; k++) {
    int n = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : 4;
    prev = n == 1 ? *p : *p & (0x3F >> (n - 1));
    for (int b = 1; b < n && p[b]; b++) prev = (prev << 6) | (p[b] & 0x3F);
    p += n;
  }
  if (prev != ch) return false;

  g.n = 0;
  for (const char* p = list; *p && g.n < MAX;) {
    const char* e = strchr(p, ' ');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    if (len < sizeof g.items[0]) { memcpy(g.items[g.n], p, len); g.items[g.n][len] = 0; g.n++; }
    p += len;
    while (*p == ' ') p++;
  }
  g.ta = ta;
  g.sel = 0;
  g.panel = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g.panel);
  lv_obj_set_size(g.panel, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(g.panel, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g.panel, color::surface2, 0);
  lv_obj_set_style_border_width(g.panel, 1, 0);
  lv_obj_set_style_border_color(g.panel, color::line, 0);
  lv_obj_set_style_radius(g.panel, 10, 0);
  lv_obj_set_style_pad_all(g.panel, 4, 0);
  lv_obj_set_style_pad_column(g.panel, 2, 0);
  lv_obj_set_flex_flow(g.panel, LV_FLEX_FLOW_ROW);
  lv_obj_remove_flag(g.panel, LV_OBJ_FLAG_SCROLLABLE);
  for (int k = 0; k < g.n; k++) {
    lv_obj_t* c = lv_obj_create(g.panel);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 30, 32);
    lv_obj_set_style_radius(c, 7, 0);
    lv_obj_set_style_bg_color(c, color::accent, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, item_cb, LV_EVENT_CLICKED, (void*)(intptr_t)k);
    lv_obj_t* l = lv_label_create(c);
    lv_label_set_text(l, g.items[k]);
    lv_obj_set_style_text_font(l, font_title, 0);
    lv_obj_center(l);
  }
  paint();
  // above the field, left edge under the cursor's column when possible
  lv_obj_update_layout(g.panel);
  lv_area_t a;
  lv_obj_get_coords(ta, &a);
  int32_t w = lv_obj_get_width(g.panel), h = lv_obj_get_height(g.panel);
  int32_t x = a.x1, y = a.y1 - h - 4;
  if (y < 22) y = a.y2 + 4;   // no room above: below
  int32_t sw = lv_display_get_horizontal_resolution(nullptr);
  if (x + w > sw - 4) x = sw - 4 - w;
  if (x < 4) x = 4;
  lv_obj_set_pos(g.panel, x, y);
  return true;
}

bool accent_key(uint32_t key) {
  if (!g.panel) return false;
  if (!g.ta || lv_group_get_focused(group()) != g.ta) { close(); return false; }
  switch (key) {
    case LV_KEY_LEFT: case LV_KEY_PREV: case LV_KEY_UP:
      g.sel = (g.sel + g.n - 1) % g.n; paint(); return true;
    case LV_KEY_RIGHT: case LV_KEY_NEXT: case LV_KEY_DOWN:
      g.sel = (g.sel + 1) % g.n; paint(); return true;
    case LV_KEY_ENTER: pick(g.sel); return true;
    case LV_KEY_ESC: close(); return true;
    default: close(); return false;
  }
}
}  // namespace ui
