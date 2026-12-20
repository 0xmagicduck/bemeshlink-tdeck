// Region downloads: one bundle request at a time over Wi-Fi, written to the SD card in 16 KB steps.
// Bundles already on the card are skipped, so a job survives pauses, lost Wi-Fi and reboots (the job
// and its position are saved in settings). Runs from the app's bg_loop, with or without the screen.
#include "map_tiles.h"
#include "map_core.h"
#include "core/net.h"
#include "core/settings.h"
#include "core/storage.h"
#include "core/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace maptiles {
using namespace mapcore;

static Job g_job;
static Progress g_p;
static int g_z;          // zoom being walked
static uint32_t g_i;     // bundle index within that zoom's range
static Range g_r;
static bool g_req;       // a request is in flight
static Writer g_w;
static uint32_t g_retry_at;
static int g_errors;
static uint32_t g_gen;
static uint32_t g_saved_at;
static int g_cur_z;      // bundle being fetched or written
static uint32_t g_cur_bx, g_cur_by;

uint32_t job_bundles(const Job& j) {
  uint32_t n = 0;
  for (int z = j.zmin; z <= j.zmax; z++) n += range_count(bundles_in(j.west, j.south, j.east, j.north, z));
  return n;
}

static void save() {
  if (!g_p.active) {
    settings::erase("map_dl");
    return;
  }
  char s[120];
  snprintf(s, sizeof s, "%s|%s|%.5f|%.5f|%.5f|%.5f|%d|%d|%d|%u|%u|%d", g_job.id, g_job.name, g_job.west, g_job.south,
           g_job.east, g_job.north, g_job.zmin, g_job.zmax, g_z, (unsigned)g_i, (unsigned)g_p.done, g_p.paused);
  settings::set_str("map_dl", s);
  g_saved_at = sys::millis();
}

// Progress only, at most every 30 s: each NVS write wears flash and a page erase stalls the loop.
// After a reboot the job re-walks a few bundles it already has, which it skips quickly.
static void save_progress() {
  if (sys::millis() - g_saved_at >= 30000) save();
}

static void set_activity() { on_progress(g_p); }

void dl_boot() {
  char s[120];
  if (!settings::get_str("map_dl", s, sizeof s)) return;
  Job j{};
  int zmin, zmax, z, paused;
  unsigned i, done;
  char* f[12];
  int n = 0;
  for (char* t = strtok(s, "|"); t && n < 12; t = strtok(nullptr, "|")) f[n++] = t;
  if (n != 12) { settings::erase("map_dl"); return; }
  snprintf(j.id, sizeof j.id, "%s", f[0]);
  snprintf(j.name, sizeof j.name, "%s", f[1]);
  j.west = atof(f[2]); j.south = atof(f[3]); j.east = atof(f[4]); j.north = atof(f[5]);
  zmin = atoi(f[6]); zmax = atoi(f[7]); z = atoi(f[8]); i = strtoul(f[9], nullptr, 10);
  done = strtoul(f[10], nullptr, 10); paused = atoi(f[11]);
  if (zmin < MIN_Z || zmax > MAX_Z || zmin > zmax || z < zmin || z > zmax) { settings::erase("map_dl"); return; }
  j.zmin = zmin; j.zmax = zmax;
  g_job = j;
  g_p = {};
  g_p.active = true;
  g_p.paused = paused;
  snprintf(g_p.id, sizeof g_p.id, "%s", j.id);
  snprintf(g_p.name, sizeof g_p.name, "%s", j.name);
  g_p.total = job_bundles(j);
  g_p.done = done > g_p.total ? g_p.total : done;
  g_z = z;
  g_r = bundles_in(j.west, j.south, j.east, j.north, z);
  g_i = i < range_count(g_r) ? i : 0;
  set_activity();
}

void dl_start(const Job& j) {
  dl_cancel();
  g_job = j;
  g_p = {};
  g_p.active = true;
  snprintf(g_p.id, sizeof g_p.id, "%s", j.id);
  snprintf(g_p.name, sizeof g_p.name, "%s", j.name);
  g_p.total = job_bundles(j);
  g_z = j.zmin;
  g_i = 0;
  g_r = bundles_in(j.west, j.south, j.east, j.north, g_z);
  g_errors = 0;
  g_retry_at = 0;
  save();
  set_activity();
}

void dl_pause(bool paused) {
  if (!g_p.active) return;
  g_p.paused = paused;
  g_errors = 0;
  g_retry_at = 0;
  save();
  set_activity();
}

void dl_cancel() {
  g_gen++;   // drops an answer still on its way
  g_req = false;
  writer_abort(g_w);
  bool was = g_p.active;
  g_p.active = false;
  g_p.finished = false;
  save();
  if (was) set_activity();
}

Progress dl_progress() { return g_p; }

static void advance() {
  g_p.done++;
  if (++g_i >= range_count(g_r)) {
    g_i = 0;
    if (++g_z <= g_job.zmax) g_r = bundles_in(g_job.west, g_job.south, g_job.east, g_job.north, g_z);
  }
}

static void finish() {
  g_p.active = false;
  g_p.finished = true;
  g_p.done = g_p.total;
  // remembered per region, so the list can say "Téléchargée" (zoom range in one int)
  char key[16];
  snprintf(key, sizeof key, "mapok_%.9s", g_job.id);
  settings::set_int(key, g_job.zmin << 8 | g_job.zmax);
  // and its box: "Autour de moi" moves with me, so deleting it later must use the box it was saved with
  char bb[64];
  snprintf(key, sizeof key, "mapbb_%.9s", g_job.id);
  snprintf(bb, sizeof bb, "%.5f|%.5f|%.5f|%.5f", g_job.west, g_job.south, g_job.east, g_job.north);
  settings::set_str(key, bb);
  save();
  set_activity();
}

// A bundle on the card is whole when its last tile ends with QOI's end marker (8 bytes read).
static bool on_card(const char* path) {
  int64_t size = storage::size(path);
  if (size < BUNDLE_HEADER + 8) return false;
  uint8_t tail[8];
  uint32_t got = 0;
  static const uint8_t end[8] = {0, 0, 0, 0, 0, 0, 0, 1};
  return storage::read_at(path, (uint32_t)size - 8, tail, 8, got) && got == 8 && memcmp(tail, end, 8) == 0;
}

static void on_answer(const net::Response& r, void* ctx) {
  if ((uint32_t)(uintptr_t)ctx != g_gen || !g_req) return;
  g_req = false;
  if (r.status == 200 && bundle_valid((const uint8_t*)r.body.data(), r.body.size(), g_cur_z, g_cur_bx, g_cur_by)) {
    char path[64];
    bundle_path(path, sizeof path, g_cur_z, g_cur_bx, g_cur_by);
    writer_start(g_w, path, r.body);
    g_errors = 0;
    g_p.waiting = false;
  } else if (r.status == 404) {
    g_p.missing++;   // not rendered for this place (outside the packs): skip it
    advance();
    save_progress();
    set_activity();
  } else {
    // offline, timeout, server trouble or a damaged answer: back off, then retry the same bundle
    g_errors++;
    g_p.waiting = true;
    g_retry_at = sys::millis() + (g_errors < 6 ? 5000u * g_errors : 60000u);
  }
}

void dl_loop() {
  if (!g_p.active || g_p.paused) return;
  if (g_w.active()) {
    uint32_t size = g_w.body.size();
    int r = writer_step(g_w);
    if (r > 0) {
      g_p.bytes += size;
      advance();
      save_progress();
      set_activity();
    } else if (r < 0) {
      g_p.waiting = true;   // card full or removed: wait and retry
      g_retry_at = sys::millis() + 10000;
    }
    return;
  }
  if (g_req) return;
  if ((int32_t)(sys::millis() - g_retry_at) < 0) return;
  if (!storage::mounted() || net::state() != net::State::Online) {
    if (!g_p.waiting) { g_p.waiting = true; set_activity(); }
    return;
  }
  g_p.waiting = false;
  // skip what is already on the card, a few checks per pass
  for (int k = 0; k < 4; k++) {
    if (g_z > g_job.zmax) { finish(); return; }
    uint32_t w = g_r.bx1 - g_r.bx0 + 1;
    uint32_t bx = g_r.bx0 + g_i % w, by = g_r.by0 + g_i / w;
    char path[64];
    bundle_path(path, sizeof path, g_z, bx, by);
    if (g_z > SERVER_MAX_Z) { g_p.missing++; advance(); continue; }
    if (on_card(path)) { advance(); continue; }
    char url[160];
    snprintf(url, sizeof url, "%s/tiles/device/%s/%d/%u/%u.bmt", net::api_base(), STYLE, g_z, (unsigned)bx, (unsigned)by);
    g_cur_z = g_z;
    g_cur_bx = bx;
    g_cur_by = by;
    g_req = true;
    net::request("GET", url, std::string(), nullptr, on_answer, (void*)(uintptr_t)g_gen);
    return;
  }
  save_progress();
  set_activity();
}

bool dl_remove_step(const Job& j, uint32_t& cursor) {
  // cursor walks every bundle of every zoom of the job
  uint32_t base = 0;
  int removed = 0;
  for (int z = j.zmin; z <= j.zmax; z++) {
    Range r = bundles_in(j.west, j.south, j.east, j.north, z);
    uint32_t n = range_count(r), w = r.bx1 - r.bx0 + 1;
    while (cursor < base + n) {
      if (removed == 2) return false;   // an SD delete can take ~10 ms
      uint32_t i = cursor - base;
      char path[64];
      bundle_path(path, sizeof path, z, r.bx0 + i % w, r.by0 + i / w);
      storage::remove(path);
      cursor++;
      removed++;
    }
    base += n;
  }
  return true;
}
}  // namespace maptiles
