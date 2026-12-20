// Nœuds: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Nœuds");
  ui::empty_state(ui::column(root), LV_SYMBOL_LIST, "Nœuds", "Bientôt disponible.");
}

App app_nodes = {"nodes", "Nœuds", LV_SYMBOL_LIST, 0, create, nullptr, nullptr, nullptr, nullptr, false};
