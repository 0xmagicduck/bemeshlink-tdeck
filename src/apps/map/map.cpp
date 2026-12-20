// Carte: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Carte");
  ui::empty_state(ui::column(root), LV_SYMBOL_IMAGE, "Carte", "Bientôt disponible.");
}

App app_map = {"map", "Carte", LV_SYMBOL_IMAGE, 0, create, nullptr, nullptr, nullptr, nullptr, false};
