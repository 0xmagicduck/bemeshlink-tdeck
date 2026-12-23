#include "map_data.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/storage.h"
#include "core/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mapdata {
using namespace mapcore;

static bool g_dirty;
bool take_dirty() { bool d = g_dirty; g_dirty = false; return d; }
void mark_dirty() { g_dirty = true; }

// ---------------------------------------------------------------- contacts
static Contact* g_contacts;
static int g_ncontacts, g_cap;

void refresh_contacts() {
  int n = mesh_api::contact_count();
  if (n > g_cap) {
    Contact* c = (Contact*)realloc(g_contacts, sizeof(Contact) * n);
    if (!c) return;
    g_contacts = c;
    g_cap = n;
  }
  g_ncontacts = 0;
  for (int i = 0; i < n; i++) {
    mesh_api::Contact c;
    if (!mesh_api::contact_at(i, c) || (c.lat_e6 == 0 && c.lon_e6 == 0)) continue;
    Contact& o = g_contacts[g_ncontacts++];
    o.lat = c.lat_e6 / 1e6f;
    o.lon = c.lon_e6 / 1e6f;
    o.type = c.type;
    memcpy(o.name, c.name, sizeof o.name);
    o.name[sizeof o.name - 1] = 0;
    memcpy(o.key, c.pub_key, 32);
    o.last_heard = c.last_heard;
  }
  g_dirty = true;
}
int contact_count() { return g_ncontacts; }
const Contact* contacts() { return g_contacts; }

// ---------------------------------------------------------------- bemeshlink.app nodes
static constexpr int MAX_NODES = 1000, PAGE = 200;
static constexpr const char* CACHE = "/maps/nodes.bin";
static Node* g_nodes;      // what the map draws
static Node* g_next;       // pages being fetched
static int g_nnodes, g_nnext;
static bool g_loading, g_error;
static uint32_t g_fetched_ms, g_epoch;
static bool g_fetched_once;

static bool alloc() {
  if (!g_nodes) g_nodes = (Node*)malloc(sizeof(Node) * MAX_NODES);
  if (!g_next) g_next = (Node*)malloc(sizeof(Node) * MAX_NODES);
  return g_nodes && g_next;
}

struct CacheHead { char magic[4]; uint32_t count, epoch, size; };

void net_load_cache() {
  if (g_nnodes || !alloc()) return;
  CacheHead h;
  uint32_t got;
  if (!storage::read_at(CACHE, 0, &h, sizeof h, got) || got != sizeof h || memcmp(h.magic, "BMN1", 4) ||
      h.size != sizeof(Node) || h.count > MAX_NODES)
    return;
  if (storage::read_at(CACHE, sizeof h, g_nodes, sizeof(Node) * h.count, got) && got == sizeof(Node) * h.count) {
    g_nnodes = h.count;
    g_epoch = h.epoch;
    g_dirty = true;
  }
}

static void save_cache() {
  uint32_t bytes = sizeof(CacheHead) + sizeof(Node) * g_nnodes;
  uint8_t* buf = (uint8_t*)malloc(bytes);
  if (!buf) return;
  CacheHead h{{'B', 'M', 'N', '1'}, (uint32_t)g_nnodes, g_epoch, sizeof(Node)};
  memcpy(buf, &h, sizeof h);
  memcpy(buf + sizeof h, g_nodes, sizeof(Node) * g_nnodes);
  storage::write(CACHE, buf, bytes);   // ~30 KB, once per fetch
  free(buf);
}

static void request_page(int offset);

static void on_page(const net::Response& r, void* ctx) {
  int offset = (int)(intptr_t)ctx, next = -1;
  int added = r.status == 200 ? parse_nodes(r.body.data(), r.body.size(), g_next + g_nnext, MAX_NODES - g_nnext, next) : -1;
  if (added < 0) {   // keep the list and the cache we have
    g_loading = false;
    g_error = true;
    g_dirty = true;
    g_fetched_ms = sys::millis();   // do not hammer the server: wait for the next period
    return;
  }
  g_nnext += added;
  if (next > offset && next < MAX_NODES * 2 && g_nnext < MAX_NODES) {
    request_page(next);
    return;
  }
  Node* t = g_nodes;
  g_nodes = g_next;
  g_next = t;
  g_nnodes = g_nnext;
  g_loading = false;
  g_error = false;
  g_fetched_once = true;
  g_fetched_ms = sys::millis();
  g_epoch = mesh_api::now();
  g_dirty = true;
  if (storage::mounted()) save_cache();
}

static void request_page(int offset) {
  char url[160];
  snprintf(url, sizeof url, "%s/api/v1/nodes?region=true&limit=%d&offset=%d", net::api_base(), PAGE, offset);
  net::request("GET", url, std::string(), nullptr, on_page, (void*)(intptr_t)offset);
}

void net_refresh() {
  if (g_loading || net::state() != net::State::Online || !alloc()) return;
  if (g_fetched_once || g_error)
    if (sys::millis() - g_fetched_ms < 10 * 60 * 1000u) return;
  g_loading = true;
  g_nnext = 0;
  request_page(0);
}

int net_count() { return g_nnodes; }
const Node* net_nodes() { return g_nodes; }
bool net_loading() { return g_loading; }
bool net_error() { return g_error; }
uint32_t net_fetched_at() { return g_nnodes ? g_epoch : 0; }

// ---------------------------------------------------------------- wardrive trail
static constexpr int MAX_TRAIL = 4000;
static constexpr uint32_t MAX_CSV = 256 * 1024;   // shortcut: reads the file's start only; fine below ~6000 lines
static constexpr const char* TRAIL_PATH = "/wardrive/trail.csv";   // wds::TRAIL_PATH (apps/wardrive/wd_session.h)
static TrailPoint* g_trail;
static int g_ntrail;
static uint32_t g_trail_size;   // of the flash file it was read from; 0 = from the SD card, or none
static uint32_t g_trail_off;    // bytes of that file parsed, up to its last complete row
static char g_trail_tail[24];   // the parsed bytes just before g_trail_off
static uint32_t g_trail_gen;

static void keep_tail(const char* buf, uint32_t upto) {   // buf[0, upto) ends at g_trail_off
  uint32_t t = upto < sizeof g_trail_tail ? upto : sizeof g_trail_tail;
  memcpy(g_trail_tail, buf + upto - t, t);
}

// A running session only appends rows: read and parse the new ones alone, not the whole file again.
// The last parsed bytes must read the same, else a new session rewrote the file. False: reload it all.
static bool trail_grow(uint32_t size) {
  if (!g_trail || !g_trail_size || size <= g_trail_off || size - g_trail_off > MAX_CSV) return false;
  uint32_t t = g_trail_off < sizeof g_trail_tail ? g_trail_off : sizeof g_trail_tail;
  uint32_t n = size - g_trail_off + t, got = 0;
  char* buf = (char*)malloc(n);
  bool ok = buf && sys::file_read_at(TRAIL_PATH, g_trail_off - t, buf, n, got) && got >= t && !memcmp(buf, g_trail_tail, t);
  if (ok) {
    size_t used;
    g_ntrail = trail_append(g_trail, g_ntrail, MAX_TRAIL, buf + t, got - t, &used);
    if (g_ntrail == MAX_TRAIL) g_trail_gen++;   // shortcut: may have dropped the oldest; the map reprojects all
    g_trail_off += used;
    keep_tail(buf, used + t);
    g_trail_size = size;
  }
  free(buf);
  return ok;
}

void trail_load() {
  const char* path = TRAIL_PATH;
  uint32_t size = sys::file_size(path);
  if (trail_grow(size)) return;
  trail_free();
  g_trail_gen++;
  g_trail_size = size;
  bool sd = false;
  if (!size && storage::mounted()) {
    int64_t s = storage::size(path);
    if (s > 0) { size = (uint32_t)s; sd = true; }
  }
  if (!size) return;
  if (size > MAX_CSV) size = MAX_CSV;
  char* buf = (char*)malloc(size + 1);
  g_trail = (TrailPoint*)malloc(sizeof(TrailPoint) * MAX_TRAIL);
  uint32_t got = 0;
  bool ok = buf && g_trail && (sd ? storage::read_at(path, 0, buf, size, got) : sys::file_read(path, buf, size, got));
  size_t used = 0;
  if (ok) g_ntrail = trail_append(g_trail, 0, MAX_TRAIL, buf, got, &used);
  g_trail_off = used;
  if (ok) keep_tail(buf, used);
  free(buf);
  if (!g_ntrail) trail_free();
}
void trail_free() {
  free(g_trail);
  g_trail = nullptr;
  g_ntrail = 0;
}
bool trail_changed() { return sys::file_size(TRAIL_PATH) != g_trail_size; }
int trail_count() { return g_ntrail; }
const TrailPoint* trail() { return g_trail; }
uint32_t trail_gen() { return g_trail_gen; }
}  // namespace mapdata
