// Réglages on the device: MeshCore prefs through MeshApiBridge, BLE through main.cpp's interface manager.
#include <Arduino.h>
#include <SPIFFS.h>
#include <esp_timer.h>
#include <helpers/MultiSerialInterface.h>
#include "settings_mesh.h"
#include "core/mesh_bridge.h"
#include "core/settings.h"
#include <SHA256.h>

extern MultiSerialInterface interface_manager;   // main.cpp

namespace sethw {

void default_scope(char* out, size_t n) { snprintf(out, n, "%s", MeshApiBridge::prefs().default_scope_name); }

// What CMD_SET_DEFAULT_FLOOD_SCOPE stores: the name and the key of "#name" (TransportKeyStore::getAutoKeyFor).
void set_default_scope(const char* region) {
  NodePrefs& p = MeshApiBridge::prefs();
  memset(p.default_scope_name, 0, sizeof p.default_scope_name);
  memset(p.default_scope_key, 0, sizeof p.default_scope_key);
  if (region && *region) {
    snprintf(p.default_scope_name, sizeof p.default_scope_name, "%s", region);
    char tag[33];
    snprintf(tag, sizeof tag, "#%s", region);
    uint8_t h[32];
    SHA256 sha;
    sha.update(tag, strlen(tag));
    sha.finalize(h, sizeof h);
    memcpy(p.default_scope_key, h, sizeof p.default_scope_key);
  }
  MeshApiBridge::save_prefs();
}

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
  return p ? p : ble_pin();   // 0 (reset from the phone app): main.cpp draws one at the next boot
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

bool multi_acks() { return MeshApiBridge::prefs().multi_acks != 0; }

void set_multi_acks(bool on) {
  MeshApiBridge::prefs().multi_acks = on ? 1 : 0;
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

static void insert_sorted(FileInfo* out, int& n, int max, const FileInfo& fi) {
  int i;
  if (n < max) i = n++;
  else if (max > 0 && fi.size > out[max - 1].size) i = max - 1;
  else return;
  while (i > 0 && out[i - 1].size < fi.size) { out[i] = out[i - 1]; i--; }
  out[i] = fi;
}

int fs_files(FileInfo* out, int max) {
  int n = 0;
  uint32_t blobs = 0;
  File root = SPIFFS.open("/");
  if (!root) return 0;
  // Opening a SPIFFS file scans the whole lookup table, and MeshCore keeps one /bl/ advert blob per
  // contact (hundreds): list names only and open just the few other files, so the loop never stalls.
  for (String path = root.getNextFileName(); path.length(); path = root.getNextFileName()) {
    if (path.startsWith("/bl/")) { blobs++; continue; }
    File f = SPIFFS.open(path);
    if (!f) continue;
    FileInfo fi;
    snprintf(fi.name, sizeof fi.name, "%s", path.c_str());
    fi.size = f.size();
    f.close();
    insert_sorted(out, n, max, fi);
  }
  if (blobs) {
    FileInfo fi = {"/bl/", blobs * 256};   // estimate: each blob (<= 255 bytes) fills one SPIFFS page
    insert_sorted(out, n, max, fi);
  }
  return n;
}
}  // namespace sethw
