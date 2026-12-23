// SD card on the T-Deck Plus: FAT through the Arduino SD library, on the SPI bus the radio and the
// display share (target.cpp). Everything runs on the main loop task, like every other SPI user.
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <string.h>
#include "storage.h"

extern SPIClass shared_spi;   // board/target.cpp

namespace storage {

static constexpr int PIN_SD_CS = 39;
static bool g_mounted;
static uint32_t g_last_try;
static int64_t g_used = -1;   // cached: FAT free-space scans can take a while on big cards

// SD.cardType() is cached at mount, so a pulled card still looks present: read a sector to know. Called
// after any failed access (a missing file costs one 512-byte read) and now and then from begin().
static bool alive() {
  static uint8_t* sector = (uint8_t*)malloc(512);   // PSRAM
  if (!sector || SD.readRAW(sector, 0)) return true;
  SD.end();   // the next begin() mounts again
  g_mounted = false;
  return false;
}
static void failed() { if (g_mounted) alive(); }

bool begin() {
  uint32_t now = millis();
  if (g_mounted) {
    static uint32_t checked;
    if (now - checked < 2000) return true;
    checked = now;
    if (alive()) return true;
  }
  if (g_last_try && now - g_last_try < 5000) return false;   // probing an empty slot costs ~100 ms
  g_last_try = now;
  // Fast first; some cards only answer at a lower clock on this shared bus.
  static const uint32_t speeds[] = {20000000, 4000000};
  for (uint32_t hz : speeds) {
    if (SD.begin(PIN_SD_CS, shared_spi, hz, "/sd", 4)) {
      if (SD.cardType() != CARD_NONE) { g_mounted = true; g_used = -1; return true; }
      SD.end();
    }
  }
  digitalWrite(PIN_SD_CS, HIGH);
  return false;
}

bool mounted() { return g_mounted; }
uint64_t total_bytes() { return g_mounted ? SD.totalBytes() : 0; }
uint64_t used_bytes() {
  if (!g_mounted) return 0;
  if (g_used < 0) g_used = SD.usedBytes();
  return g_used;
}
uint64_t free_bytes() { uint64_t t = total_bytes(), u = used_bytes(); return t > u ? t - u : 0; }
static void used_add(int64_t n) { if (g_used >= 0) g_used = g_used + n < 0 ? 0 : g_used + n; }

bool exists(const char* path) { return g_mounted && SD.exists(path); }

int64_t size(const char* path) {
  if (!g_mounted) return -1;
  fs::File f = SD.open(path, FILE_READ);
  if (!f) { failed(); return -1; }
  int64_t n = f.isDirectory() ? 0 : f.size();
  f.close();
  return n;
}

bool mkdirs(const char* dir) {
  if (!g_mounted || !dir || dir[0] != '/') return false;
  char p[128];
  snprintf(p, sizeof p, "%s", dir);
  for (char* s = p + 1;; s++) {
    if (*s == '/' || *s == 0) {
      char c = *s;
      *s = 0;
      if (!SD.exists(p) && !SD.mkdir(p)) return false;
      if (!c) break;
      *s = c;
    }
  }
  return true;
}

static bool parent_dirs(const char* path) {
  const char* slash = strrchr(path, '/');
  if (!slash || slash == path) return true;
  char d[128];
  snprintf(d, sizeof d, "%.*s", (int)(slash - path), path);
  return mkdirs(d);
}

bool remove(const char* path) {
  if (!g_mounted) return false;
  int64_t n = size(path);
  bool ok = SD.remove(path) || SD.rmdir(path);
  if (ok && n > 0) used_add(-n);
  return ok;
}

bool rename(const char* from, const char* to) {
  if (!g_mounted) return false;
  if (SD.exists(to)) SD.remove(to);
  return SD.rename(from, to);
}

bool read_at(const char* path, uint32_t offset, void* buf, uint32_t len, uint32_t& got) {
  got = 0;
  if (!g_mounted) return false;
  fs::File f = SD.open(path, FILE_READ);
  if (!f) { failed(); return false; }
  bool ok = f.seek(offset);
  if (ok) got = f.read((uint8_t*)buf, len);
  f.close();
  if (ok && len && !got) failed();
  return ok;
}

bool write(const char* path, const void* buf, uint32_t len) {
  if (!g_mounted || !parent_dirs(path)) return false;
  char tmp[136];
  snprintf(tmp, sizeof tmp, "%s.part", path);
  fs::File f = SD.open(tmp, FILE_WRITE);
  if (!f) { failed(); return false; }
  bool ok = f.write((const uint8_t*)buf, len) == len;
  f.close();
  if (!ok) { SD.remove(tmp); failed(); return false; }
  int64_t old = size(path);
  if (!rename(tmp, path)) return false;
  used_add((int64_t)len - (old > 0 ? old : 0));
  return true;
}

bool append(const char* path, const void* buf, uint32_t len) {
  if (!g_mounted || !parent_dirs(path)) return false;
  fs::File f = SD.open(path, FILE_APPEND);
  if (!f) { failed(); return false; }
  bool ok = f.write((const uint8_t*)buf, len) == len;
  f.close();
  if (ok) used_add(len);
  else failed();
  return ok;
}

struct File { fs::File f; };

File* open(const char* path, const char* mode) {
  if (!g_mounted) return nullptr;
  const char* m = mode[0] == 'w' ? FILE_WRITE : mode[0] == 'a' ? FILE_APPEND : FILE_READ;
  if (mode[0] != 'r' && !parent_dirs(path)) return nullptr;
  fs::File f = SD.open(path, m);
  if (!f) { failed(); return nullptr; }
  if (f.isDirectory()) return nullptr;
  return new File{f};
}
// A handle outliving a lost card only errors (the VFS entry is gone); callers close it.
int32_t read(File* f, void* buf, uint32_t len) {
  if (!f) return -1;
  int32_t n = (int32_t)f->f.read((uint8_t*)buf, len);
  if (len && n <= 0 && f->f.position() < f->f.size()) failed();
  return n;
}
int32_t write(File* f, const void* buf, uint32_t len) {
  if (!f) return -1;
  size_t n = f->f.write((const uint8_t*)buf, len);
  used_add(n);
  if (n != len) failed();
  return n == len ? (int32_t)n : -1;
}
bool seek(File* f, uint32_t pos) { return f && f->f.seek(pos); }
uint32_t size(File* f) { return f ? f->f.size() : 0; }
void close(File* f) {
  if (!f) return;
  f->f.close();
  delete f;
}

bool list(const char* dir, ListFn fn, void* ctx) {
  if (!g_mounted) return false;
  fs::File d = SD.open(dir);
  if (!d) { failed(); return false; }
  if (!d.isDirectory()) return false;
  for (fs::File e = d.openNextFile(); e; e = d.openNextFile()) {
    const char* name = strrchr(e.name(), '/');
    bool go = fn(name ? name + 1 : e.name(), e.isDirectory(), e.isDirectory() ? 0 : e.size(), ctx);
    e.close();
    if (!go) break;
  }
  d.close();
  return true;
}
}  // namespace storage
