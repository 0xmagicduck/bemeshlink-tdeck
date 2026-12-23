#include <Arduino.h>
#include <Preferences.h>
#include <SPIFFS.h>
#include <nvs_flash.h>
#include "settings.h"

namespace settings {

static Preferences& prefs() {
  static Preferences p;
  static bool open = p.begin("bml", false);
  (void)open;
  return p;
}

int32_t get_int(const char* key, int32_t def) { return prefs().getInt(key, def); }
void set_int(const char* key, int32_t v) { prefs().putInt(key, v); }

bool get_str(const char* key, char* out, size_t len, const char* def) {
  if (!prefs().isKey(key)) { snprintf(out, len, "%s", def ? def : ""); return false; }
  prefs().getString(key, out, len);
  return true;
}
void set_str(const char* key, const char* v) { prefs().putString(key, v); }
void erase(const char* key) { prefs().remove(key); }

void factory_reset() {
  disableLoopWDT();   // the format takes long; the reboot below re-arms it
  prefs().clear();
  SPIFFS.format();
  nvs_flash_erase();
  ESP.restart();
}
}  // namespace settings
