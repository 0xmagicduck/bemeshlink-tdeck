#include <Arduino.h>
#include <SPIFFS.h>
#include "sys.h"

namespace sys {
uint32_t millis() { return ::millis(); }
uint32_t free_heap() { return ESP.getFreeHeap(); }
uint32_t free_psram() { return ESP.getFreePsram(); }
const char* version() { return BML_VERSION; }
const char* git_rev() { return BML_GIT_REV; }

// A reset between file_write's remove and rename leaves only the complete side file: take it back.
static void adopt(const char* path) {
  char tmp[64];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  if (!SPIFFS.exists(path) && SPIFFS.exists(tmp)) SPIFFS.rename(tmp, path);
}

bool file_read(const char* path, void* buf, uint32_t max, uint32_t& len) {
  adopt(path);
  File f = SPIFFS.open(path, "r");
  if (!f) return false;
  len = f.read((uint8_t*)buf, max);
  f.close();
  return true;
}

bool file_read_at(const char* path, uint32_t offset, void* buf, uint32_t max, uint32_t& len) {
  adopt(path);
  File f = SPIFFS.open(path, "r");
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
  adopt(path);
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
  adopt(path);
  File f = SPIFFS.open(path, "r");
  if (!f) return 0;
  uint32_t n = f.size();
  f.close();
  return n;
}
}  // namespace sys
