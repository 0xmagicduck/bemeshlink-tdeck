// Simulator stand-ins for gps, power, settings and sys.
#include "gps.h"
#include "power.h"
#include "settings.h"
#include "sys.h"
#include <map>
#include <string>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

uint32_t sim_millis();   // sim/main_sim.cpp

namespace gps {
static bool g_on = true;
bool present() { return true; }
bool enabled() { return g_on; }
void set_enabled(bool on) { g_on = on; }
Fix fix() { Fix f{g_on, 50.84660, 4.35280, 61.f, 23.5f, 72.f, 0.9f, 9, 1797600000u}; return f; }
}

namespace power {
static uint8_t g_b = 12; static uint16_t g_t = 60;
uint16_t battery_mv() { return 3920; }
uint8_t battery_percent() { return 68; }
bool on_usb() { return false; }
bool charging() { return false; }
int minutes_left() { return 9 * 60 + 20; }
static bool g_eco_auto = true, g_eco_forced;
bool eco() { return g_eco_forced; }
bool eco_auto() { return g_eco_auto; }
void set_eco_auto(bool on) { g_eco_auto = on; }
bool eco_forced() { return g_eco_forced; }
void set_eco_forced(bool on) { g_eco_forced = on; }
uint8_t eco_threshold() { return 20; }
uint8_t brightness() { return g_b; }
static bool g_night_dim;   // the simulator has no night hours: the switch alone counts
uint8_t brightness_cap() { return g_night_dim ? 3 : g_eco_forced ? 4 : 16; }
void set_brightness(uint8_t l) { g_b = l; }
static uint8_t g_k = 64;
uint8_t keyboard_light() { return g_k; }
void set_keyboard_light(uint8_t l) { g_k = l; }
uint16_t screen_timeout_s() { return g_t; }
void set_screen_timeout_s(uint16_t s) { g_t = s; }
void screen_wake() {}
bool screen_on() { return true; }
void screen_off() {}
bool night_dim() { return g_night_dim; }
void set_night_dim(bool on) { g_night_dim = on; }
void tick() {}
void reboot() { flush(); }
void shutdown() { flush(); }
}

namespace settings {
static std::map<std::string, int32_t> g_i;
static std::map<std::string, std::string> g_s;
int32_t get_int(const char* k, int32_t d) { auto it = g_i.find(k); return it == g_i.end() ? d : it->second; }
void set_int(const char* k, int32_t v) { g_i[k] = v; }
bool get_str(const char* k, char* out, size_t len, const char* d) {
  auto it = g_s.find(k);
  snprintf(out, len, "%s", it == g_s.end() ? (d ? d : "") : it->second.c_str());
  return it != g_s.end();
}
void set_str(const char* k, const char* v) { g_s[k] = v; }
void erase(const char* k) { g_i.erase(k); g_s.erase(k); }
void factory_reset() { g_i.clear(); g_s.clear(); }
}

namespace sys {
uint32_t millis() { return sim_millis(); }
uint32_t free_heap() { return 182000; }
uint32_t free_psram() { return 7400000; }
const char* version() { return BML_VERSION; }
const char* git_rev() { return BML_GIT_REV; }
Diag diag() {
  Diag d{};
  d.reset_reason = 1;
  d.uptime_s = sim_millis() / 1000;
  d.heap_free = 182000; d.heap_min = 121000; d.psram_free = 7400000; d.psram_min = 6900000;
  return d;
}
static std::string full(const char* p) { mkdir(SIM_DIR "/out", 0755); mkdir(SIM_DIR "/out/fs", 0755); return std::string(SIM_DIR "/out/fs") + p; }
bool file_read(const char* p, void* buf, uint32_t max, uint32_t& len) {
  FILE* f = fopen(full(p).c_str(), "rb"); if (!f) return false;
  len = fread(buf, 1, max, f); fclose(f); return true;
}
bool file_read_at(const char* p, uint32_t off, void* buf, uint32_t max, uint32_t& len) {
  FILE* f = fopen(full(p).c_str(), "rb"); if (!f) return false;
  bool ok = fseek(f, off, SEEK_SET) == 0;
  len = ok ? fread(buf, 1, max, f) : 0; fclose(f); return ok;
}
bool file_write(const char* p, const void* buf, uint32_t len) {
  FILE* f = fopen(full(p).c_str(), "wb"); if (!f) return false;
  bool ok = fwrite(buf, 1, len, f) == len; fclose(f); return ok;
}
bool file_append(const char* p, const void* buf, uint32_t len) {
  FILE* f = fopen(full(p).c_str(), "ab"); if (!f) return false;
  bool ok = fwrite(buf, 1, len, f) == len; fclose(f); return ok;
}
bool file_remove(const char* p) { return remove(full(p).c_str()) == 0; }
uint32_t file_size(const char* p) { struct stat st; return stat(full(p).c_str(), &st) == 0 ? st.st_size : 0; }
}

#include "sound.h"
namespace sound_hw { void play(const sound::Melody&, uint8_t) {} }
