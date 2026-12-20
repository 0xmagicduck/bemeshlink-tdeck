// Mise à jour: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Mise à jour");
  ui::empty_state(ui::column(root), LV_SYMBOL_DOWNLOAD, "Mise à jour", "Bientôt disponible.");
}

App app_update = {"update", "Mise à jour", LV_SYMBOL_DOWNLOAD, 0, create, nullptr, nullptr, nullptr, nullptr, false};
