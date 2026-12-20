// Simulator SD card: writes go to sim/out/sd; reads fall back to sim/fixtures/sd, a read-only seed
// (offline map bundles of central Brussels). BML_SIM_NO_SD=1 in the environment removes the card.
#include "storage.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <set>

namespace storage {

static const std::string kRoot = SIM_DIR "/out/sd";
static const std::string kSeed = SIM_DIR "/fixtures/sd";
static bool g_mounted;

static bool is_file(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
static bool is_dir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
// Where a path reads from: the writable root first, then the seed.
static std::string rd(const char* path) {
  std::string w = kRoot + path;
  if (is_file(w) || is_dir(w)) return w;
  return kSeed + path;
}
static std::string wr(const char* path) { return kRoot + path; }

static bool mkdirs_abs(const std::string& p) {
  for (size_t i = 1; i <= p.size(); i++) {
    if (i == p.size() || p[i] == '/') {
      std::string d = p.substr(0, i);
      if (!is_dir(d) && mkdir(d.c_str(), 0755) != 0) return false;
    }
  }
  return true;
}
static bool parent_dirs(const std::string& p) {
  size_t s = p.rfind('/');
  return s == std::string::npos || s == 0 || mkdirs_abs(p.substr(0, s));
}

bool begin() {
  const char* no = getenv("BML_SIM_NO_SD");
  g_mounted = !(no && *no == '1');
  if (g_mounted) mkdirs_abs(kRoot);
  return g_mounted;
}
bool mounted() { return g_mounted; }
uint64_t total_bytes() { return g_mounted ? 31914983424ull : 0; }
uint64_t used_bytes() { return g_mounted ? 4261412864ull : 0; }
uint64_t free_bytes() { return total_bytes() - used_bytes(); }

bool exists(const char* path) { std::string p = rd(path); return g_mounted && (is_file(p) || is_dir(p)); }
int64_t size(const char* path) {
  struct stat st;
  if (!g_mounted || stat(rd(path).c_str(), &st) != 0) return -1;
  return S_ISDIR(st.st_mode) ? 0 : st.st_size;
}
bool mkdirs(const char* dir) { return g_mounted && mkdirs_abs(wr(dir)); }
bool remove(const char* path) { return g_mounted && ::remove(wr(path).c_str()) == 0; }
bool rename(const char* from, const char* to) {
  return g_mounted && parent_dirs(wr(to)) && ::rename(wr(from).c_str(), wr(to).c_str()) == 0;
}

bool read_at(const char* path, uint32_t offset, void* buf, uint32_t len, uint32_t& got) {
  got = 0;
  if (!g_mounted) return false;
  FILE* f = fopen(rd(path).c_str(), "rb");
  if (!f) return false;
  bool ok = fseek(f, offset, SEEK_SET) == 0;
  if (ok) got = fread(buf, 1, len, f);
  fclose(f);
  return ok;
}

bool write(const char* path, const void* buf, uint32_t len) {
  if (!g_mounted || !parent_dirs(wr(path))) return false;
  std::string tmp = wr(path) + ".part";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(buf, 1, len, f) == len;
  fclose(f);
  return ok && ::rename(tmp.c_str(), wr(path).c_str()) == 0;
}

bool append(const char* path, const void* buf, uint32_t len) {
  if (!g_mounted || !parent_dirs(wr(path))) return false;
  FILE* f = fopen(wr(path).c_str(), "ab");
  if (!f) return false;
  bool ok = fwrite(buf, 1, len, f) == len;
  fclose(f);
  return ok;
}

struct File { FILE* f; };
File* open(const char* path, const char* mode) {
  if (!g_mounted) return nullptr;
  std::string p = mode[0] == 'r' ? rd(path) : wr(path);
  if (mode[0] != 'r' && !parent_dirs(p)) return nullptr;
  if (mode[0] == 'r' && !is_file(p)) return nullptr;
  FILE* f = fopen(p.c_str(), mode[0] == 'w' ? "wb" : mode[0] == 'a' ? "ab" : "rb");
  return f ? new File{f} : nullptr;
}
int32_t read(File* f, void* buf, uint32_t len) { return f ? (int32_t)fread(buf, 1, len, f->f) : -1; }
int32_t write(File* f, const void* buf, uint32_t len) { return f && fwrite(buf, 1, len, f->f) == len ? (int32_t)len : -1; }
bool seek(File* f, uint32_t pos) { return f && fseek(f->f, pos, SEEK_SET) == 0; }
uint32_t size(File* f) {
  if (!f) return 0;
  long at = ftell(f->f);
  fseek(f->f, 0, SEEK_END);
  long n = ftell(f->f);
  fseek(f->f, at, SEEK_SET);
  return n;
}
void close(File* f) {
  if (!f) return;
  fclose(f->f);
  delete f;
}

bool list(const char* dir, ListFn fn, void* ctx) {
  if (!g_mounted) return false;
  std::set<std::string> seen;
  bool any = false;
  for (const std::string& base : {kRoot + dir, kSeed + dir}) {
    DIR* d = opendir(base.c_str());
    if (!d) continue;
    any = true;
    while (dirent* e = readdir(d)) {
      if (e->d_name[0] == '.' || !seen.insert(e->d_name).second) continue;
      std::string p = base + "/" + e->d_name;
      struct stat st;
      stat(p.c_str(), &st);
      if (!fn(e->d_name, S_ISDIR(st.st_mode), S_ISDIR(st.st_mode) ? 0 : st.st_size, ctx)) { closedir(d); return true; }
    }
    closedir(d);
  }
  return any;
}
}  // namespace storage
