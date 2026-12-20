// Réglages: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Réglages");
  ui::empty_state(ui::column(root), LV_SYMBOL_SETTINGS, "Réglages", "Bientôt disponible.");
}

App app_settings = {"settings", "Réglages", LV_SYMBOL_SETTINGS, 0, create, nullptr, nullptr, nullptr, nullptr, false};
