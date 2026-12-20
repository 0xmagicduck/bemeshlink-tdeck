// Réglages on the device: MeshCore prefs through MeshApiBridge, BLE through main.cpp's interface manager.
#include <Arduino.h>
#include <SPIFFS.h>
#include <esp_timer.h>
#include <helpers/MultiSerialInterface.h>
#include "settings_mesh.h"
#include "core/mesh_bridge.h"
#include "core/settings.h"

extern MultiSerialInterface interface_manager;   // main.cpp

namespace sethw {

bool ble_enabled() { return interface_manager.isBluetoothEnabled(); }

void ble_set_enabled(bool on) {
  settings::set_int("ble_on", on);
  if (on) interface_manager.enableBluetooth();
  else interface_manager.disableBluetooth();
}

void ble_apply_saved() {
  if (!settings::get_int("ble_on", 1)) interface_manager.disableBluetooth();
}

uint32_t ble_pin() { return MeshApiBridge::mesh().getBLEPin(); }

uint32_t ble_pin_saved() {
  uint32_t p = MeshApiBridge::prefs().ble_pin;
  return p ? p : BLE_PIN_CODE;   // main.cpp falls back to the build default
}

void ble_set_pin(uint32_t pin) {
  MeshApiBridge::prefs().ble_pin = pin;
  MeshApiBridge::save_prefs();
}

void ble_name(char* out, size_t n) {
  NodePrefs& p = MeshApiBridge::prefs();
  if (p.ble_name[0]) snprintf(out, n, "%s", p.ble_name);
  else snprintf(out, n, "%s%s", BLE_NAME_PREFIX, p.node_name);
}

uint32_t random_u32() { return esp_random(); }

bool share_location() { return MeshApiBridge::prefs().advert_loc_policy != ADVERT_LOC_NONE; }

void set_share_location(bool on) {
  MeshApiBridge::prefs().advert_loc_policy = on ? ADVERT_LOC_SHARE : ADVERT_LOC_NONE;
  MeshApiBridge::save_prefs();
}

bool auto_add() { return (MeshApiBridge::prefs().manual_add_contacts & 1) == 0; }

void set_auto_add(bool on) {
  uint8_t& m = MeshApiBridge::prefs().manual_add_contacts;
  m = on ? (m & ~1) : (m | 1);
  MeshApiBridge::save_prefs();
}

const char* meshcore_version() { return FIRMWARE_VERSION; }
uint32_t uptime_s() { return (uint32_t)(esp_timer_get_time() / 1000000); }
uint32_t heap_total() { return ESP.getHeapSize(); }
uint32_t psram_total() { return ESP.getPsramSize(); }

bool fs_usage(uint32_t& used, uint32_t& total) {
  total = SPIFFS.totalBytes();
  used = SPIFFS.usedBytes();
  return total > 0;
}

int fs_files(FileInfo* out, int max) {
  int n = 0;
  File root = SPIFFS.open("/");
  if (!root) return 0;
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    FileInfo fi;
    snprintf(fi.name, sizeof fi.name, "%s", f.path());
    fi.size = f.size();
    f.close();
    // keep the list sorted by size, largest first
    int i;
    if (n < max) i = n++;
    else if (max > 0 && fi.size > out[max - 1].size) i = max - 1;
    else continue;
    while (i > 0 && out[i - 1].size < fi.size) { out[i] = out[i - 1]; i--; }
    out[i] = fi;
  }
  return n;
}
}  // namespace sethw
