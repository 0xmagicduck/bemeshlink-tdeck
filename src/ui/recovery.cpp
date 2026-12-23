#include "recovery.h"
#include "internal.h"
#include "ui.h"

namespace ui {

lv_obj_t* recovery_screen() {
  if (!group()) theme_init(lv_display_get_default());
  lv_obj_t* scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, color::bg, 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_t* col = page(scr);
  lv_obj_set_size(col, W, H);
  auto text = [col](const char* t, const lv_font_t* font, lv_color_t c) {
    lv_obj_t* l = lv_label_create(col);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
  };
  text(LV_SYMBOL_WARNING "  Mémoire illisible", font_title, color::danger);
  text("Les contacts, les messages et l’identité du nœud n’ont pas pu être relus. Rien n’a été effacé.",
       font_body, color::text);
  text("Éteignez puis rallumez pour réessayer.", font_body, color::text);
  text("Pour tout effacer et repartir de zéro, maintenez la boule enfoncée 5 secondes.", font_small,
       color::text_dim);
  return progress(col, 0);
}
}  // namespace ui
