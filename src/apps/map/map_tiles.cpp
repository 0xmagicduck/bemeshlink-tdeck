// Tile cache: PSRAM slots filled from SD bundles in small steps, with on-demand bundle fetches from
// bemeshlink.app and blurry-but-useful upscales of a lower zoom while nothing better exists.
#include "map_tiles.h"
#include "map_core.h"
#include "core/net.h"
#include "core/storage.h"
#include "core/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace maptiles {
using namespace mapcore;

static constexpr uint32_t PX = TILE * TILE;
static constexpr int MAX_UP = 3;   // upscale at most 8x from an ancestor

struct Slot {
  int8_t z;
  uint32_t x, y;
  State st;
  bool approx;
  bool wanted;
  uint32_t used;
  uint16_t* px;
};
static Slot g_slot[SLOTS];
static uint16_t* g_pool;
static uint16_t* g_tmp;   // an ancestor tile, decoded before upscaling
static uint32_t g_frame;
static uint32_t g_gen;    // bumps on begin/end so late network callbacks know they are stale

// ---- loader: one tile at a time ----
enum class Stage : uint8_t { Idle, Read, Decode };
static Stage g_stage;
static int g_ls;                  // slot being loaded
static int8_t g_lz;               // key it was loaded for
static uint32_t g_lx, g_ly;
static int g_up;                  // levels upscaled (0 = exact)
static storage::File* g_file;
static char g_file_path[64];   // bundle being read, removed if damaged
static uint8_t* g_buf;
static uint32_t g_cap, g_len, g_got;
static Qoi g_qoi;

// ---- online ----
static bool g_online;
static bool g_fetching, g_failed_last;
static uint64_t g_fetch_key;
static Writer g_writer;
// The last fetched bundle stays in memory: tiles show at once, and without an SD card at all.
// shortcut: one bundle only; a view across two bundles without a card refetches when panning back.
static uint64_t g_mem_key;
static std::string g_mem;
struct Failed { uint64_t key; uint32_t until; };
static Failed g_failed[24];
static int g_nfailed;

static uint64_t bkey(int z, uint32_t bx, uint32_t by) { return (uint64_t)z << 48 | (uint64_t)bx << 24 | by; }

static bool failed_recently(uint64_t k) {
  for (int i = 0; i < g_nfailed; i++)
    if (g_failed[i].key == k) return (int32_t)(g_failed[i].until - sys::millis()) > 0;
  return false;
}
// Not on the server: leave it for 10 minutes. Network trouble: try again shortly.
static void mark_failed(uint64_t k, bool absent) {
  uint32_t until = sys::millis() + (absent ? 600000u : 15000u);
  for (int i = 0; i < g_nfailed; i++) if (g_failed[i].key == k) { g_failed[i].until = until; return; }
  if (g_nfailed == (int)(sizeof g_failed / sizeof g_failed[0])) memmove(g_failed, g_failed + 1, sizeof g_failed - sizeof g_failed[0]), g_nfailed--;
  g_failed[g_nfailed++] = {k, until};
}

// Bundles the card did not have a moment ago (5 s; forgotten at once when one is written).
static Failed g_absent[32];
static int g_nabsent;
static bool absent_recently(uint64_t k) {
  for (int i = 0; i < g_nabsent; i++)
    if (g_absent[i].key == k) return (int32_t)(g_absent[i].until - sys::millis()) > 0;
  return false;
}
static void mark_absent(uint64_t k) {
  for (int i = 0; i < g_nabsent; i++)
    if (g_absent[i].key == k) { if ((int32_t)(g_absent[i].until - sys::millis()) <= 0) g_absent[i].until = sys::millis() + 5000; return; }
  if (g_nabsent == (int)(sizeof g_absent / sizeof g_absent[0])) memmove(g_absent, g_absent + 1, sizeof g_absent - sizeof g_absent[0]), g_nabsent--;
  g_absent[g_nabsent++] = {k, sys::millis() + 5000};
}

bool begin() {
  if (g_pool) return true;
  g_pool = (uint16_t*)malloc((size_t)SLOTS * PX * 2);
  g_tmp = (uint16_t*)malloc(PX * 2);
  if (!g_pool || !g_tmp) { free(g_pool); free(g_tmp); g_pool = g_tmp = nullptr; return false; }
  for (int i = 0; i < SLOTS; i++) g_slot[i] = {-1, 0, 0, State::Empty, false, false, 0, g_pool + (size_t)i * PX};
  g_gen++;
  return true;
}

static void stop_load() {
  if (g_file) storage::close(g_file);
  g_file = nullptr;
  g_stage = Stage::Idle;
}

void end() {
  stop_load();
  writer_abort(g_writer);
  free(g_pool);
  free(g_tmp);
  free(g_buf);
  g_pool = g_tmp = nullptr;
  g_buf = nullptr;
  g_cap = 0;
  g_fetching = false;
  std::string().swap(g_mem);
  g_mem_key = 0;
  g_gen++;
}

void frame_begin() {
  g_frame++;
  for (auto& s : g_slot) s.wanted = false;
}

int want(int z, uint32_t x, uint32_t y) {
  if (!g_pool) return -1;
  int lru = -1;
  for (int i = 0; i < SLOTS; i++) {
    Slot& s = g_slot[i];
    if (s.z == z && s.x == x && s.y == y && s.st != State::Empty) {
      s.wanted = true;
      s.used = g_frame;
      return i;
    }
    if (s.wanted || (g_stage != Stage::Idle && i == g_ls)) continue;
    if (lru < 0 || s.st == State::Empty || (g_slot[lru].st != State::Empty && s.used < g_slot[lru].used)) lru = i;
  }
  if (lru < 0) return -1;
  Slot& s = g_slot[lru];
  s = {(int8_t)z, x, y, State::Queued, false, true, g_frame, s.px};
  return lru;
}

void frame_end() {
  // queued tiles that left the screen are dropped; ready ones stay cached
  for (auto& s : g_slot)
    if (!s.wanted && (s.st == State::Queued || s.st == State::Fetching)) s.st = State::Empty;
}

State state(int i) { return i >= 0 && i < SLOTS ? g_slot[i].st : State::Empty; }
bool approx(int i) { return i >= 0 && i < SLOTS && g_slot[i].approx; }
const uint16_t* pixels(int i) { return i >= 0 && i < SLOTS && g_slot[i].st == State::Ready ? g_slot[i].px : nullptr; }
void set_online(bool on) { g_online = on; }
bool fetching() { return g_fetching || g_writer.active(); }
bool fetch_failed() { return g_failed_last; }
bool busy() {
  for (auto& s : g_slot)
    if (s.wanted && (s.st == State::Queued || s.st == State::Fetching || s.st == State::Loading)) return true;
  return false;
}

// ---- network ----
static void on_fetch(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_gen) return;   // the map closed meanwhile
  g_fetching = false;
  int z = g_fetch_key >> 48;
  uint32_t bx = (g_fetch_key >> 24) & 0xFFFFFF, by = g_fetch_key & 0xFFFFFF;
  bool ok = r.status == 200 && bundle_valid((const uint8_t*)r.body.data(), r.body.size(), z, bx, by);
  g_failed_last = !ok && r.status != 404;
  if (ok) {
    g_mem = r.body;
    g_mem_key = g_fetch_key;
    if (storage::mounted()) {
      char path[64];
      bundle_path(path, sizeof path, z, bx, by);
      g_writer.tmp = ".view";   // not ".part": a pack download may be writing the same bundle
      writer_start(g_writer, path, r.body);
    }
    // waiting tiles load now; of the upscaled ones, only those this bundle holds can get sharper
    // (reloading the others would decode and upscale the same pixels again after every fetch)
    for (auto& s : g_slot)
      if (s.st == State::Fetching || (s.st == State::Ready && s.approx && s.z == z &&
                                      s.x >> BUNDLE_SHIFT == bx && s.y >> BUNDLE_SHIFT == by))
        s.st = s.wanted ? State::Queued : State::Empty;
  } else {
    mark_failed(g_fetch_key, r.status == 404);
    for (auto& s : g_slot)
      if (s.st == State::Fetching) s.st = State::Queued;   // try the lower zooms instead
  }
}

static void start_fetch(int z, uint32_t bx, uint32_t by) {
  char url[160];
  snprintf(url, sizeof url, "%s/tiles/device/%s/%d/%u/%u.bmt", net::api_base(), STYLE, z, (unsigned)bx, (unsigned)by);
  g_fetching = true;
  g_fetch_key = bkey(z, bx, by);
  net::request("GET", url, std::string(), nullptr, on_fetch, (void*)(uintptr_t)g_gen);
}

// ---- loader ----
static void upscale(const uint16_t* src, uint16_t* dst, uint32_t x, uint32_t y, int d) {
  int f = 1 << d, s = TILE >> d;
  int ox = (x & (f - 1)) * s, oy = (y & (f - 1)) * s;
  for (int j = 0; j < TILE; j++) {
    const uint16_t* row = src + (oy + j / f) * TILE + ox;
    uint16_t* out = dst + j * TILE;
    for (int i = 0; i < TILE; i++) out[i] = row[i >> d];
  }
}

static bool same_key(int i) { return g_slot[i].z == g_lz && g_slot[i].x == g_lx && g_slot[i].y == g_ly; }

// Picks where slot i's pixels come from and starts reading. Returns false when the tile must wait.
static bool start_load(int i) {
  Slot& s = g_slot[i];
  for (int d = 0; d <= MAX_UP && s.z - d >= 0; d++) {
    int z = s.z - d;
    uint32_t x = s.x >> d, y = s.y >> d, bx = x >> BUNDLE_SHIFT, by = y >> BUNDLE_SHIFT;
    if (d > 0) {   // an exact ancestor already in the cache: upscale it at once
      for (auto& a : g_slot)
        if (a.z == z && a.x == x && a.y == y && a.st == State::Ready && !a.approx) {
          upscale(a.px, s.px, s.x, s.y, d);
          s.st = State::Ready;
          s.approx = true;
          return true;
        }
    }
    if (bkey(z, bx, by) == g_mem_key && !g_mem.empty()) {   // just fetched: straight from memory
      uint32_t off, len;
      const uint8_t* m = (const uint8_t*)g_mem.data();
      if (!bundle_entry(m, bundle_slot(x, y), g_mem.size(), off, len) || len == 0) continue;
      if (len > g_cap) {
        uint8_t* b = (uint8_t*)realloc(g_buf, len);
        if (!b) { s.st = State::Missing; return true; }
        g_buf = b;
        g_cap = len;
      }
      memcpy(g_buf, m + off, len);
      if (!qoi_begin(g_qoi, g_buf, len) || g_qoi.w != TILE || g_qoi.h != TILE) continue;   // network data: never overrun a slot
      g_ls = i; g_lz = s.z; g_lx = s.x; g_ly = s.y; g_up = d;
      s.st = State::Loading;
      g_stage = Stage::Decode;
      return true;
    }
    uint64_t k = bkey(z, bx, by);
    char path[64];
    bundle_path(path, sizeof path, z, bx, by);
    // A failed open walks the card's directories (15 ms): a tile waiting for its turn to be fetched
    // must not pay it on every pass.
    storage::File* f = absent_recently(k) ? nullptr : storage::open(path, "r");
    if (!f) {
      mark_absent(k);
      if (d == 0 && z <= SERVER_MAX_Z && g_online && net::state() == net::State::Online && !failed_recently(k)) {
        if (g_fetching || g_writer.active()) {
          if (g_fetch_key == k) { s.st = State::Fetching; return true; }
          return false;   // one fetch at a time: come back to this tile
        }
        start_fetch(z, bx, by);
        s.st = State::Fetching;
        return true;
      }
      continue;
    }
    uint8_t head[BUNDLE_HEADER];
    uint32_t off, len;
    bool ok = storage::read(f, head, sizeof head) == (int32_t)sizeof head && bundle_head_ok(head, z, bx, by) &&
              bundle_entry(head, bundle_slot(x, y), storage::size(f), off, len);
    if (!ok || len == 0 || !storage::seek(f, off)) {
      storage::close(f);
      continue;   // not in this bundle (edge of a pack): try a lower zoom
    }
    if (len > g_cap) {
      uint8_t* b = (uint8_t*)realloc(g_buf, len);
      if (!b) { storage::close(f); s.st = State::Missing; return true; }
      g_buf = b;
      g_cap = len;
    }
    g_file = f;
    snprintf(g_file_path, sizeof g_file_path, "%s", path);
    g_len = len;
    g_got = 0;
    g_ls = i;
    g_lz = s.z;
    g_lx = s.x;
    g_ly = s.y;
    g_up = d;
    s.st = State::Loading;
    g_stage = Stage::Read;
    return true;
  }
  s.st = State::Missing;
  return true;
}

// One bounded step of the current load; returns true when a tile became ready.
static bool load_step() {
  if (!same_key(g_ls)) { stop_load(); return false; }   // evicted while loading
  Slot& s = g_slot[g_ls];
  if (g_stage == Stage::Read) {
    uint32_t n = g_len - g_got > 16384 ? 16384 : g_len - g_got;
    int32_t r = storage::read(g_file, g_buf + g_got, n);
    if (r <= 0) { stop_load(); s.st = State::Missing; return false; }
    g_got += r;
    if (g_got == g_len) {
      storage::close(g_file);
      g_file = nullptr;
      if (!qoi_complete(g_buf, g_len)) {   // cut short by an old download: fetch it again
        storage::remove(g_file_path);
        g_stage = Stage::Idle;
        s.st = s.wanted ? State::Queued : State::Empty;
        return false;
      }
      if (!qoi_begin(g_qoi, g_buf, g_len) || g_qoi.w != TILE || g_qoi.h != TILE) { g_stage = Stage::Idle; s.st = State::Missing; return false; }
      g_stage = Stage::Decode;
    }
    return false;
  }
  QoiStatus st = qoi_decode(g_qoi, g_up ? g_tmp : s.px, 16384);
  if (st == QoiStatus::More) return false;
  g_stage = Stage::Idle;
  if (st == QoiStatus::Error) { s.st = State::Missing; return false; }
  if (g_up) upscale(g_tmp, s.px, s.x, s.y, g_up);
  s.approx = g_up > 0;
  s.st = State::Ready;
  return true;
}

bool pump(uint32_t budget_ms) {
  if (!g_pool) return false;
  uint32_t t0 = sys::millis();
  bool changed = false;
  do {
    if (g_writer.active()) {
      if (writer_step(g_writer) == 1) g_nabsent = 0;   // the card has it now (a failed write only costs a refetch later)
      continue;
    }
    if (g_stage != Stage::Idle) {
      changed |= load_step();
      continue;
    }
    // next wanted tile in queue order (the view asks for the centre first)
    int next = -1;
    for (int i = 0; i < SLOTS; i++)
      if (g_slot[i].wanted && g_slot[i].st == State::Queued && (next < 0 || g_slot[i].used > g_slot[next].used)) next = i;
    if (next < 0) break;
    // start_load may decline (another fetch is in flight): try the other queued tiles
    bool started = false;
    for (int i = next, n = 0; n < SLOTS; n++, i = (i + 1) % SLOTS) {
      if (!g_slot[i].wanted || g_slot[i].st != State::Queued) continue;
      if (start_load(i)) {
        started = true;
        if (g_slot[i].st == State::Ready) changed = true;
        break;
      }
    }
    if (!started) break;
  } while (sys::millis() - t0 < budget_ms);
  return changed;
}

// ---- chunked SD writer ----
void writer_start(Writer& w, const char* path, const std::string& body) {
  writer_abort(w);
  w.body = body;
  w.pos = 0;
  snprintf(w.path, sizeof w.path, "%s", path);
}

void writer_abort(Writer& w) {
  if (w.file) {
    storage::close((storage::File*)w.file);
    char part[72];
    snprintf(part, sizeof part, "%s%s", w.path, w.tmp);
    storage::remove(part);
  }
  w.file = nullptr;
  w.path[0] = 0;
  std::string().swap(w.body);
}

int writer_step(Writer& w) {
  if (!w.active()) return 1;
  char part[72];
  snprintf(part, sizeof part, "%s%s", w.path, w.tmp);
  if (!w.file) {
    w.file = storage::open(part, "w");
    if (!w.file) { writer_abort(w); return -1; }
  }
  uint32_t n = w.body.size() - w.pos > 16384 ? 16384 : w.body.size() - w.pos;
  if (n && storage::write((storage::File*)w.file, w.body.data() + w.pos, n) != (int32_t)n) { writer_abort(w); return -1; }
  w.pos += n;
  if (w.pos < w.body.size()) return 0;
  storage::close((storage::File*)w.file);
  w.file = nullptr;
  bool ok = storage::rename(part, w.path);
  w.path[0] = 0;
  std::string().swap(w.body);
  return ok ? 1 : -1;
}
}  // namespace maptiles
