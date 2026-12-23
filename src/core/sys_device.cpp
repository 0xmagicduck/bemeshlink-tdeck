#include <Arduino.h>
#include <SPIFFS.h>
#include <esp_core_dump.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include "sys.h"

namespace sys {
uint32_t millis() { return ::millis(); }
uint32_t free_heap() { return ESP.getFreeHeap(); }
uint32_t free_psram() { return ESP.getFreePsram(); }
const char* version() { return BML_VERSION; }
Diag diag() {
  Diag d{};
  d.reset_reason = (int)esp_reset_reason();
  d.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
  d.heap_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  d.heap_min = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  d.psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  d.psram_min = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
  esp_core_dump_summary_t* s = (esp_core_dump_summary_t*)malloc(sizeof *s);
  if (s && esp_core_dump_get_summary(s) == ESP_OK) {
    d.crash = true;
    snprintf(d.crash_task, sizeof d.crash_task, "%s", s->exc_task);
    d.crash_pc = s->exc_pc;
    d.crash_depth = s->exc_bt_info.depth < 16 ? s->exc_bt_info.depth : 16;
    memcpy(d.crash_bt, s->exc_bt_info.bt, d.crash_depth * sizeof d.crash_bt[0]);
    snprintf(d.crash_elf, sizeof d.crash_elf, "%s", (const char*)s->app_elf_sha256);
  }
  free(s);
  return d;
}
const char* git_rev() { return BML_GIT_REV; }

// A reset between file_write's remove and rename leaves only the complete side file: take it back.
static void adopt(const char* path) {
  char tmp[64];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  if (SPIFFS.exists(tmp)) SPIFFS.rename(tmp, path);   // refused when path exists
}
// Looks for a side file only when the file is missing: SPIFFS opens are slow.
static File open_read(const char* path) {
  File f = SPIFFS.open(path, "r");
  if (f) return f;
  adopt(path);
  return SPIFFS.open(path, "r");
}

bool file_read(const char* path, void* buf, uint32_t max, uint32_t& len) {
  File f = open_read(path);
  if (!f) return false;
  len = f.read((uint8_t*)buf, max);
  f.close();
  return true;
}

bool file_read_at(const char* path, uint32_t offset, void* buf, uint32_t max, uint32_t& len) {
  File f = open_read(path);
  if (!f) return false;
  bool ok = f.seek(offset);
  len = ok ? f.read((uint8_t*)buf, max) : 0;
  f.close();
  return ok;
}

bool file_write(const char* path, const void* buf, uint32_t len) {
  char tmp[64];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  File f = SPIFFS.open(tmp, "w");
  if (!f) return false;
  bool ok = f.write((const uint8_t*)buf, len) == len;
  f.close();
  if (!ok) { SPIFFS.remove(tmp); return false; }
  SPIFFS.remove(path);
  return SPIFFS.rename(tmp, path);
}

bool file_append(const char* path, const void* buf, uint32_t len) {
  if (!SPIFFS.exists(path)) adopt(path);
  File f = SPIFFS.open(path, "a");
  if (!f) return false;
  bool ok = f.write((const uint8_t*)buf, len) == len;
  f.close();
  return ok;
}

bool file_remove(const char* path) {
  char tmp[64];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  if (SPIFFS.exists(tmp)) SPIFFS.remove(tmp);   // or the next read would bring the file back
  return SPIFFS.remove(path);
}

uint32_t file_size(const char* path) {
  File f = open_read(path);
  if (!f) return 0;
  uint32_t n = f.size();
  f.close();
  return n;
}
}  // namespace sys
