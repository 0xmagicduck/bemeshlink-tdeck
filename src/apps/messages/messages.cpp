// Messages: placeholder until the app lands.
#include "ui/ui.h"

static void create(lv_obj_t* root) {
  ui::header(root, "Messages");
  ui::empty_state(ui::column(root), LV_SYMBOL_ENVELOPE, "Messages", "Bientôt disponible.");
}

App app_messages = {"messages", "Messages", LV_SYMBOL_ENVELOPE, 0, create, nullptr, nullptr, nullptr, nullptr, false};
