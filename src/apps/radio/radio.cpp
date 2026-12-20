// Radio: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Radio");
  ui::empty_state(ui::column(root), LV_SYMBOL_AUDIO, "Radio", "Bientôt disponible.");
}

App app_radio = {"radio", "Radio", LV_SYMBOL_AUDIO, 0, create, nullptr, nullptr, nullptr, nullptr, false};
