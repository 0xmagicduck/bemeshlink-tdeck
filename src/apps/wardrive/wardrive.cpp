// Wardrive: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Wardrive");
  ui::empty_state(ui::column(root), LV_SYMBOL_GPS, "Wardrive", "Bientôt disponible.");
}

App app_wardrive = {"wardrive", "Wardrive", LV_SYMBOL_GPS, 0, create, nullptr, nullptr, nullptr, nullptr, false};
