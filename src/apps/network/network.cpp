// Réseau: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Réseau");
  ui::empty_state(ui::column(root), LV_SYMBOL_EYE_OPEN, "Réseau", "Bientôt disponible.");
}

App app_network = {"network", "Réseau", LV_SYMBOL_EYE_OPEN, 0, create, nullptr, nullptr, nullptr, nullptr, false};
