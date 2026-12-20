// Simulator twin of settings_mesh_device.cpp.
#include "settings_mesh.h"
#include "core/settings.h"
#include "core/mesh_api.h"
#include "core/sys.h"
#include <stdio.h>
#include <string.h>

namespace sethw {
static uint32_t g_pin_saved = 482913;
static bool g_share = true, g_auto = true;

bool ble_enabled() { return settings::get_int("ble_on", 1); }
void ble_set_enabled(bool on) { settings::set_int("ble_on", on); }
void ble_apply_saved() {}
uint32_t ble_pin() { return mesh_api::self().ble_pin; }
uint32_t ble_pin_saved() { return g_pin_saved; }
void ble_set_pin(uint32_t pin) { g_pin_saved = pin; }
void ble_name(char* out, size_t n) { snprintf(out, n, "BeMeshLink-%s", mesh_api::self().name); }
uint32_t random_u32() { return 731402u; }   // fixed so screenshots are stable
bool share_location() { return g_share; }
void set_share_location(bool on) { g_share = on; }
bool auto_add() { return g_auto; }
static char g_scope[31] = "be";
void default_scope(char* out, size_t n) { snprintf(out, n, "%s", g_scope); }
void set_default_scope(const char* r) { snprintf(g_scope, sizeof g_scope, "%s", r); }
void set_auto_add(bool on) { g_auto = on; }
static bool g_multi;
bool multi_acks() { return g_multi; }
void set_multi_acks(bool on) { g_multi = on; }
const char* meshcore_version() { return "v1.19.0"; }
uint32_t uptime_s() { return 3 * 3600 + 12 * 60 + sys::millis() / 1000; }
uint32_t heap_total() { return 320000; }
uint32_t psram_total() { return 8 * 1024 * 1024; }
bool fs_usage(uint32_t& used, uint32_t& total) { used = 1258291; total = 3565158; return true; }
int fs_files(FileInfo* out, int max) {
  static const FileInfo f[] = {{"/contacts3", 612000}, {"/msgs/ch0", 402112}, {"/msgs/dm", 151880},
                               {"/bl/", 87 * 256}, {"/channels2", 2720}, {"/prefs.json", 1210}, {"/identity/_main.id", 96}};
  int n = 0;
  for (auto& x : f) if (n < max) out[n++] = x;
  return n;
}
}  // namespace sethw
