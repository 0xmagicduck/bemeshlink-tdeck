#include "netdata.h"
#include "jsonr.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace netdata {

static uint32_t fnv(const char* s, size_t n, uint32_t h = 2166136261u) {
  for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
  return h;
}

static float fnum(jr::V v) { return (float)jr::num(v, NAN); }

// ---------------- summary ----------------
bool parse_summary(const char* body, size_t n, Overview& o) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V level = jr::get(d, "level");
  if (!level) return false;
  o.level = jr::str_eq(level, "ok") ? LEVEL_OK : jr::str_eq(level, "warn") ? LEVEL_WARN
          : jr::str_eq(level, "bad") ? LEVEL_BAD : LEVEL_UNKNOWN;
  o.up = (int16_t)jr::integer(jr::get(d, "repeaters_up"), -1);
  o.in_service = (int16_t)jr::integer(jr::get(d, "repeaters_in_service"), -1);
  o.down = (int16_t)jr::integer(jr::get(d, "repeaters_down"), -1);
  o.followed = (int16_t)jr::integer(jr::get(d, "repeaters_followed"), -1);
  o.followed_up = (int16_t)jr::integer(jr::get(d, "repeaters_followed_up"), -1);
  o.nproblems = 0;
  jr::V p;
  for (jr::V probs = jr::get(d, "problems"); jr::next(probs, p) && o.nproblems < MAX_PROBLEMS;) {
    Problem& x = o.problems[o.nproblems];
    jr::V sev = jr::get(p, "severity");
    x.severity = jr::str_eq(sev, "critical") ? SEV_CRITICAL : jr::str_eq(sev, "warning") ? SEV_WARNING : SEV_INFO;
    if (!jr::str(jr::get(p, "simple_title_fr"), x.title, sizeof x.title) || !x.title[0])
      jr::str(jr::get(p, "simple_title"), x.title, sizeof x.title);
    if (!jr::str(jr::get(p, "action_fr"), x.action, sizeof x.action) || !x.action[0])
      jr::str(jr::get(p, "action"), x.action, sizeof x.action);
    jr::V kind = jr::get(p, "kind"), node;
    jr::next(jr::get(p, "nodes"), node);
    x.key = kind ? fnv(kind.p, kind.e - kind.p) : 0;
    if (node) x.key = fnv(node.p, node.e - node.p, x.key);
    if (x.title[0]) o.nproblems++;
  }
  return true;
}

// ---------------- score ----------------
// Keeps the last SPARK values of a series fed oldest first.
static void push(float* a, uint8_t& n, float v) {
  if (n == SPARK) { memmove(a, a + 1, (SPARK - 1) * sizeof(float)); n--; }
  a[n++] = v;
}

bool parse_score(const char* body, size_t n, const char* area, Overview& o) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  float value = fnum(jr::get(d, "value"));
  if (isnan(value)) return false;
  o.score = value;
  o.nspark = o.narea = 0;
  o.score_24h = o.area_24h = o.area_score = NAN;
  snprintf(o.area, sizeof o.area, "%s", area ? area : "");
  // history is oldest first, every 30 min; "24 h ago" = the entry closest to last ts - 86400
  jr::V hist = jr::get(d, "history"), h;
  double last_ts = 0;
  for (jr::V it; jr::next(hist, it);) last_ts = jr::num(jr::get(it, "ts"), last_ts);
  double best = 1e18;
  while (jr::next(hist, h)) {
    double ts = jr::num(jr::get(h, "ts"), 0);
    float s = fnum(jr::get(h, "score"));
    float a = o.area[0] ? fnum(jr::get(jr::get(h, "areas"), o.area)) : NAN;
    if (!isnan(s)) push(o.spark, o.nspark, s);
    if (!isnan(a)) push(o.area_spark, o.narea, a);
    double gap = fabs(ts - (last_ts - 86400));
    if (gap < best && gap < 4 * 3600) { best = gap; o.score_24h = s; o.area_24h = a; }
  }
  if (o.narea) o.area_score = o.area_spark[o.narea - 1];
  return true;
}

// ---------------- traffic ----------------
bool parse_traffic(const char* body, size_t n, Overview& o) {
  jr::V root = jr::parse(body, n), d = jr::get(root, "data");
  jr::V hours = jr::get(d, "hours"), series = jr::path(d, "series.region_packets");
  if (!hours || !series) return false;
  double generated = jr::num(jr::get(root, "generated"), 0);
  o.npkts = 0;
  o.pkts_h = NAN;
  jr::V h, v;
  while (jr::next(hours, h) && jr::next(series, v)) {
    float x = fnum(v);
    if (isnan(x)) continue;
    if (o.npkts == 24) { memmove(o.pkts, o.pkts + 1, 23 * sizeof(float)); o.npkts--; }
    o.pkts[o.npkts++] = x;
    if (jr::num(h, 0) + 3600 <= generated) o.pkts_h = x;   // the running hour is partial
  }
  return o.npkts > 0;
}

long parse_total(const char* body, size_t n) {
  return jr::integer(jr::path(jr::parse(body, n), "data.total"), -1);
}

// ---------------- nodes ----------------
static uint8_t status_of(jr::V s) {
  static const char* names[] = {"up", "uncertain", "likely-down", "down", "idle", "retired"};
  for (int i = 0; i < 6; i++) if (jr::str_eq(s, names[i])) return (uint8_t)(ST_UP + i);
  return ST_UNKNOWN;
}

uint32_t key_id(const char* hex) {
  uint32_t v = 0;
  for (int i = 0; i < 8; i++) {
    char c = hex[i];
    if (c >= '0' && c <= '9') v = v << 4 | (c - '0');
    else if (c >= 'a' && c <= 'f') v = v << 4 | (c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v = v << 4 | (c - 'A' + 10);
    else return 0;
  }
  return v;
}

const DirEntry* dir_find(const Directory& d, uint32_t id) {
  if (id) for (int i = 0; i < d.n; i++) if (d.e[i].id == id) return &d.e[i];
  return nullptr;
}

long parse_nodes_page(const char* body, size_t n, float lat, float lon, Nearby& out, Directory* dir) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V items = jr::get(d, "items");
  if (!items) return -2;
  for (jr::V it; jr::next(items, it);) {
    if (!jr::str_eq(jr::get(it, "type"), "repeater")) continue;
    uint8_t st = status_of(jr::get(it, "status"));
    if (st == ST_RETIRED) continue;
    if (dir && dir->n < DIR_MAX) {
      DirEntry& e = dir->e[dir->n];
      char pk[9] = "";
      jr::str(jr::get(it, "pk"), pk, sizeof pk);
      memset(&e, 0, sizeof e);
      e.id = key_id(pk);
      jr::str(jr::get(it, "name"), e.name, sizeof e.name);
      clean_name(e.name);
      jr::str(jr::get(it, "area"), e.area, sizeof e.area);
      if (e.id && e.name[0]) dir->n++;
    }
    float a = fnum(jr::get(it, "lat")), b = fnum(jr::get(it, "lon"));
    if (isnan(a) || isnan(b) || (a == 0 && b == 0)) continue;
    float km = distance_km(lat, lon, a, b);
    if (out.n == NEAR_MAX && km >= out.r[NEAR_MAX - 1].km) continue;
    int i = out.n < NEAR_MAX ? out.n++ : NEAR_MAX - 1;
    for (; i > 0 && out.r[i - 1].km > km; i--) out.r[i] = out.r[i - 1];   // insertion, nearest first
    Repeater& r = out.r[i];
    memset(&r, 0, sizeof r);
    jr::str(jr::get(it, "pk"), r.pk, sizeof r.pk);
    jr::str(jr::get(it, "name"), r.name, sizeof r.name);
    clean_name(r.name);
    jr::str(jr::get(it, "area"), r.area, sizeof r.area);
    r.status = st;
    r.observers = (uint8_t)fminf(255, fmaxf(0, (float)jr::integer(jr::get(it, "observers"), 0)));
    r.lat = a; r.lon = b; r.km = km;
    r.last_advert_h = fnum(jr::get(it, "last_advert_h"));
  }
  jr::V next = jr::get(d, "next_offset");
  return jr::is_null(next) || !next ? -1 : jr::integer(next, -1);
}

// ---------------- heard ----------------
bool parse_heard(const char* body, size_t n, Heard& h) {
  jr::V items = jr::path(jr::parse(body, n), "data.items");
  if (!items) return false;
  uint32_t fetched = h.fetched;
  memset(&h, 0, sizeof h);
  h.fetched = fetched;
  uint32_t hashes[256], ids[64];
  for (jr::V it; jr::next(items, it);) {
    h.receptions++;
    double tsd = jr::num(jr::get(it, "ts"), 0);
    uint32_t ts = tsd > 0 && tsd < 4294967295.0 ? (uint32_t)tsd : 0;   // the cast is undefined out of range
    if (ts > h.last) h.last = ts;
    jr::V hash = jr::get(it, "hash");
    uint32_t hk = hash ? fnv(hash.p, hash.e - hash.p) : 0;
    bool seen = false;
    for (int i = 0; i < h.adverts && !seen; i++) seen = hashes[i] == hk;
    if (!seen && h.adverts < 256) hashes[h.adverts++] = hk;
    long hops = jr::integer(jr::get(it, "hops"), 255);
    if (hops < 0 || hops > 255) hops = 255;
    float snr = fnum(jr::get(it, "snr"));
    // who heard it
    jr::V ob = jr::get(it, "observer");
    uint32_t id = ob ? fnv(ob.p, ob.e - ob.p) : 0;
    bool known = false;
    for (int i = 0; i < h.observers && !known; i++) known = ids[i] == id;
    if (!known && h.observers < 64) ids[h.observers++] = id;
    HeardBy* o = nullptr;
    for (int i = 0; i < h.nobs && !o; i++) if (h.obs[i].id == id) o = &h.obs[i];
    if (!o && h.nobs < HEARD_OBS) {   // items are newest first: the first observers met are the current ones
      o = &h.obs[h.nobs++];
      o->id = id;
      o->min_hops = 255;
      o->best_snr = NAN;
      if (!jr::str(jr::get(it, "observer_name"), o->name, sizeof o->name) || !o->name[0])
        jr::str(ob, o->name, 9);
      clean_name(o->name);
    }
    if (o) {
      o->count++;
      if (hops < o->min_hops) o->min_hops = (uint8_t)hops;
      if (!isnan(snr) && (isnan(o->best_snr) || snr > o->best_snr)) o->best_snr = snr;
      if (ts > o->last) o->last = ts;
    }
    // the first repeater on the path heard me directly
    char path[16];
    jr::str(jr::get(it, "path"), path, sizeof path);
    char* comma = strchr(path, ',');
    if (comma) *comma = 0;
    if (path[0] && strlen(path) < sizeof(Relay::prefix)) {
      Relay* r = nullptr;
      for (int i = 0; i < h.nrelays && !r; i++) if (!strcmp(h.relays[i].prefix, path)) r = &h.relays[i];
      if (!r && h.nrelays < HEARD_RELAYS) { r = &h.relays[h.nrelays++]; snprintf(r->prefix, sizeof r->prefix, "%s", path); }
      if (r) r->count++;
    }
  }
  // most receptions first (stable for equal counts: most recent first)
  for (int i = 1; i < h.nobs; i++)
    for (int j = i; j > 0 && h.obs[j].count > h.obs[j - 1].count; j--) { HeardBy t = h.obs[j]; h.obs[j] = h.obs[j - 1]; h.obs[j - 1] = t; }
  for (int i = 1; i < h.nrelays; i++)
    for (int j = i; j > 0 && h.relays[j].count > h.relays[j - 1].count; j--) { Relay t = h.relays[j]; h.relays[j] = h.relays[j - 1]; h.relays[j - 1] = t; }
  return true;
}

// ---------------- reach ----------------
bool parse_reach(const char* body, size_t n, Reach& r) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V by = jr::get(d, "by_device");
  if (!by) return false;
  r.street = fnum(jr::get(by, "street"));
  r.window = fnum(jr::get(by, "window"));
  r.roof = fnum(jr::get(by, "roof"));
  jr::str(jr::get(d, "advice"), r.advice, sizeof r.advice);
  r.nbest = 0;
  jr::V b;
  for (jr::V best = jr::get(d, "best"); jr::next(best, b) && r.nbest < 3;) {
    ReachBest& x = r.best[r.nbest++];
    memset(&x, 0, sizeof x);
    jr::str(jr::get(b, "name"), x.name, sizeof x.name);
    clean_name(x.name);
    jr::str(jr::get(b, "pk"), x.pk, sizeof x.pk);
    x.p = fnum(jr::get(b, "p"));
    x.km = fnum(jr::get(b, "km"));
    jr::str(jr::get(b, "dir"), x.dir, sizeof x.dir);
  }
  return true;
}

// ---------------- one repeater ----------------
static void name_of(jr::V v, char* out, size_t n) {
  jr::str(v, out, n);
  clean_name(out);
}

bool parse_node(const char* body, size_t n, Card& c) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  if (!jr::str(jr::get(d, "pk"), c.pk, sizeof c.pk)) return false;
  name_of(jr::get(d, "name"), c.name, sizeof c.name);
  jr::str(jr::get(d, "area"), c.area, sizeof c.area);
  c.status = status_of(jr::get(d, "status"));
  c.lat = fnum(jr::get(d, "lat"));
  c.lon = fnum(jr::get(d, "lon"));
  c.relays_24h = fnum(jr::get(d, "relays_24h"));
  c.up7 = fnum(jr::get(d, "up7"));
  c.up30 = fnum(jr::get(d, "up30"));
  c.last_advert_h = fnum(jr::get(d, "last_advert_h"));
  c.range50_km = fnum(jr::get(d, "range50_km"));
  c.duty_24h = fnum(jr::get(d, "duty_24h"));
  jr::V clock = jr::get(d, "clock");
  jr::str(jr::get(clock, "category"), c.clock, sizeof c.clock);
  c.clock_offset_s = fnum(jr::get(clock, "offset_s"));
  c.nneigh = 0;
  jr::V it;
  for (jr::V all = jr::get(d, "neighbors"); c.nneigh < NEIGH_MAX && jr::next(all, it);) {
    char pk[9] = "";
    jr::str(jr::get(it, "pk"), pk, sizeof pk);
    Neighbour x = {key_id(pk), fnum(jr::get(it, "d")), fnum(jr::get(it, "snr_in"))};
    if (x.id) c.neigh[c.nneigh++] = x;
  }
  return true;
}

bool parse_history(const char* body, size_t n, Card& c) {
  jr::V hours = jr::path(jr::parse(body, n), "data.hours");
  return jr::str(hours, c.hours, sizeof c.hours);
}

const char* clock_fr(const char* k) {
  return !strcmp(k, "ok") ? "À l’heure" : !strcmp(k, "drift") ? "Elle dérive" : !strcmp(k, "wrong") ? "Fausse"
       : !strcmp(k, "reset") ? "Remise à zéro" : !strcmp(k, "unset") ? "Jamais réglée" : "Non mesurée";
}

// ---------------- watched ----------------
int watch_find(const Watch& w, const char* pk) {
  for (int i = 0; i < w.n; i++) if (!strcmp(w.w[i].pk, pk)) return i;
  return -1;
}

int watch_update(Watched& w, uint8_t status) {
  w.status = status;
  if (status != ST_UP && !is_down(status)) return 0;
  uint8_t was = w.confirmed;
  w.confirmed = status;
  if (is_down(status)) return is_down(was) ? 0 : -1;   // already down when first watched is news too
  return is_down(was) ? 1 : 0;
}

// ---------------- province ----------------
bool parse_incidents(const char* body, size_t n, Province& p) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V items = jr::get(d, "items");
  if (!items) return false;
  p.ninc = 0;
  for (jr::V it; p.ninc < INC_MAX && jr::next(items, it);) {
    Incident& x = p.inc[p.ninc];
    memset(&x, 0, sizeof x);
    if (!jr::str(jr::get(it, "pk"), x.pk, sizeof x.pk)) continue;
    name_of(jr::get(it, "name"), x.name, sizeof x.name);
    x.status = status_of(jr::get(it, "status"));
    x.n_cut = (uint16_t)jr::integer(jr::path(it, "impact.n_cut"), 0);
    double start = jr::num(jr::get(it, "start"), 0);
    x.start = start > 0 && start < 4294967295.0 ? (uint32_t)start : 0;
    p.ninc++;
  }
  p.total = (uint16_t)jr::integer(jr::get(d, "total"), p.ninc);
  return true;
}

bool parse_bottlenecks(const char* body, size_t n, const Directory& dir, Province& p) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V busy = jr::get(d, "busy"), single = jr::get(d, "single");
  if (!busy || !single) return false;
  p.load = fnum(jr::get(jr::get(jr::path(d, "channel.areas"), p.area), "load"));
  p.nbusy = p.nsingle = 0;
  for (int pass = 0; pass < 2; pass++) {
    jr::V it, list = pass ? single : busy;
    uint8_t& count = pass ? p.nsingle : p.nbusy;
    while (count < NECK_MAX && jr::next(list, it)) {
      char pk[9] = "";
      jr::str(jr::get(it, "pk"), pk, sizeof pk);
      const DirEntry* e = dir_find(dir, key_id(pk));
      if (!e || strcmp(e->area, p.area)) continue;
      Neck& neck = (pass ? p.single : p.busy)[count++];   // GCC 13 rejects a braced list here
      neck.id = e->id;
      neck.value = fnum(jr::get(it, pass ? "n_cut" : "duty_24h"));
    }
  }
  return true;
}

// ---------------- #BEmesh ----------------
static const struct { const char* key; const char* label; const char* fix; } RULES[BEMESH_RULES] = {
  {"path_hash", "Taille des empreintes", "set path.hash.mode 1"},
  {"advert_interval", "Annonces en inondation", "set flood.advert.interval 47"},
  {"zero_hop", "Annonces directes", "set advert.interval 0"},
  {"scope", "Portée régionale", nullptr},
  {"flood_max", "Limite sans portée", "set flood.max.unscoped 4"},
  {"location", "Position", nullptr},
  {"prefix", "Préfixe de clé", nullptr},
  {"clock", "Horloge", nullptr},
};
const char* bemesh_label(int r) { return RULES[r].label; }
const char* bemesh_fix(int r) { return RULES[r].fix; }

bool parse_bemesh(const char* body, size_t n, const char* pk, Bemesh& b) {
  jr::V nodes = jr::path(jr::parse(body, n), "data.nodes");
  if (!nodes) return false;
  memset(&b, 0, sizeof b);
  jr::V checks = jr::get(jr::get(nodes, pk), "checks");
  b.found = (bool)checks;
  for (int i = 0; i < BEMESH_RULES; i++) {
    jr::V c = jr::get(checks, RULES[i].key), state, value;
    jr::next(c, state);
    value = state;
    b.value[i] = NAN;
    b.state[i] = jr::str_eq(state, "ok") ? CHECK_OK : jr::str_eq(state, "warn") ? CHECK_WARN : CHECK_UNKNOWN;
    if (state && jr::next(c, value)) b.value[i] = fnum(value);
  }
  return true;
}

// ---------------- prefixes ----------------
bool parse_prefixes(const char* body, size_t n, Prefixes& p) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V one = jr::get(d, "one_byte"), two = jr::get(d, "two_byte");
  if (!one || !two) return false;
  memset(&p, 0, sizeof p);
  for (jr::V it; p.n1 < 6 && jr::next(one, it);) {
    Prefix& x = p.one[p.n1++];
    jr::str(jr::get(it, "prefix"), x.prefix, sizeof x.prefix);
    jr::str(jr::get(it, "tier"), x.tier, sizeof x.tier);
    x.km = fnum(jr::get(it, "nearest_km"));
  }
  for (jr::V it; p.n2 < 4 && jr::next(two, it);) {
    Prefix& x = p.two[p.n2++];
    jr::str(jr::get(it, "prefix"), x.prefix, sizeof x.prefix);
    jr::str(jr::get(it, "first_tier"), x.tier, sizeof x.tier);
  }
  return true;
}
const char* tier_fr(const char* t) {
  return !strcmp(t, "free") ? "Libre ici" : !strcmp(t, "low") ? "Peu de risque" : !strcmp(t, "medium") ? "Risque moyen" : "Risqué";
}

bool score_due(const Overview& o, const char* area, uint32_t now, uint32_t max_age_s) {
  return !o.score_fetched || !o.nspark || strcmp(area, o.area) != 0 || now < o.score_fetched || now - o.score_fetched >= max_age_s;
}

void cut_utf8(char* s, size_t max) {
  if (strlen(s) <= max) return;
  while (max && ((unsigned char)s[max] & 0xC0) == 0x80) max--;
  s[max] = 0;
}

// ---------------- alerts ----------------
static bool has(const uint32_t* a, uint32_t k) {
  for (int i = 0; i < MAX_SEEN; i++) if (a[i] == k) return true;
  return false;
}
static void remember(uint32_t* a, uint32_t k) {
  if (has(a, k)) return;
  memmove(a + 1, a, (MAX_SEEN - 1) * sizeof(uint32_t));
  a[0] = k;
}

int critical_unacked(const Overview& o) {
  int n = 0;
  for (int i = 0; i < o.nproblems; i++)
    if (o.problems[i].severity == SEV_CRITICAL && !has(o.acked, o.problems[i].key)) n++;
  return n;
}

void ack_all(Overview& o) {
  for (int i = 0; i < o.nproblems; i++)
    if (o.problems[i].severity == SEV_CRITICAL) remember(o.acked, o.problems[i].key);
}

int take_new_critical(Overview& o) {
  int first = -1;
  for (int i = 0; i < o.nproblems; i++) {
    const Problem& p = o.problems[i];
    if (p.severity != SEV_CRITICAL || has(o.notified, p.key)) continue;
    if (first < 0) first = i;
    remember(o.notified, p.key);
  }
  return first;
}

// ---------------- geometry ----------------
static constexpr float RAD = 0.017453292f;

float distance_km(float lat1, float lon1, float lat2, float lon2) {
  float dlat = (lat2 - lat1) * RAD, dlon = (lon2 - lon1) * RAD;
  float a = sinf(dlat / 2) * sinf(dlat / 2) + cosf(lat1 * RAD) * cosf(lat2 * RAD) * sinf(dlon / 2) * sinf(dlon / 2);
  return 6371.0f * 2 * atan2f(sqrtf(a), sqrtf(1 - a));
}

static const char* const DIRS_FR[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};

const char* bearing_fr(float lat1, float lon1, float lat2, float lon2) {
  float y = sinf((lon2 - lon1) * RAD) * cosf(lat2 * RAD);
  float x = cosf(lat1 * RAD) * sinf(lat2 * RAD) - sinf(lat1 * RAD) * cosf(lat2 * RAD) * cosf((lon2 - lon1) * RAD);
  float deg = atan2f(y, x) / RAD;
  if (deg < 0) deg += 360;
  return DIRS_FR[(int)((deg + 22.5f) / 45) % 8];
}

const char* dir_fr(const char* en) {
  static const char* const EN[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  for (int i = 0; i < 8; i++) if (!strcmp(en, EN[i])) return DIRS_FR[i];
  return en;
}

const char* home_area(const Nearby& nb) {
  for (int i = 0; i < nb.n; i++)
    if (nb.r[i].area[0] && nb.r[i].km <= 20) return nb.r[i].area;
  return "";
}

const char* area_name(const char* code) {
  static const char* const T[][2] = {
    {"be", "Belgique"}, {"be-bru", "Bruxelles"}, {"be-vlg", "Flandre"}, {"be-wal", "Wallonie"},
    {"be-van", "Anvers"}, {"be-vbr", "Brabant flamand"}, {"be-vov", "Flandre-Orientale"},
    {"be-vwv", "Flandre-Occidentale"}, {"be-vli", "Limbourg"}, {"be-wbr", "Brabant wallon"},
    {"be-wht", "Hainaut"}, {"be-wlg", "Liège"}, {"be-wlx", "Luxembourg"}, {"be-wna", "Namur"},
  };
  for (auto& t : T) if (!strcmp(code, t[0])) return t[1];
  return code;
}

// ---------------- formatting ----------------
void fmt_ago(char* out, size_t n, long s) {
  if (s < 60) snprintf(out, n, "à l’instant");
  else if (s < 3600) snprintf(out, n, "il y a %ld min", s / 60);
  else if (s < 86400) snprintf(out, n, "il y a %ld h", s / 3600);
  else snprintf(out, n, "il y a %ld j", s / 86400);
}

void fmt_dec(char* out, size_t n, float v, int decimals) {
  char t[24];
  snprintf(t, sizeof t, "%.*f", decimals, v);
  snprintf(out, n, "%s%s", t[0] == '-' ? "−" : "", t + (t[0] == '-'));
  if (char* dot = strchr(out, '.')) *dot = ',';
}

void fmt_int(char* out, size_t n, long v) {
  char d[24];
  int len = snprintf(d, sizeof d, "%ld", v < 0 ? -v : v), o = 0;
  if (v < 0 && o < (int)n - 1) out[o++] = '-';
  for (int i = 0; i < len && o < (int)n - 1; i++) {
    out[o++] = d[i];
    if ((len - 1 - i) % 3 == 0 && i < len - 1 && o < (int)n - 1) out[o++] = ' ';
  }
  out[o] = 0;
}

void fmt_km(char* out, size_t n, float km) {
  if (!(km >= 0 && km < 1e6f)) snprintf(out, n, "–");   // NaN (a null from the server) or absurd
  else if (km < 1) snprintf(out, n, "%d m", (int)(km * 100 + 0.5f) * 10);
  else if (km < 10) { fmt_dec(out, n, km, 1); strncat(out, " km", n - strlen(out) - 1); }
  else snprintf(out, n, "%d km", (int)(km + 0.5f));
}

const char* status_fr(uint8_t st) {
  switch (st) {
    case ST_UP: return "En service";
    case ST_UNCERTAIN: return "Incertain";
    case ST_LIKELY_DOWN: return "Sans doute en panne";
    case ST_DOWN: return "En panne";
    case ST_IDLE: return "Silencieux";
    case ST_RETIRED: return "Retiré";
    default: return "Inconnu";
  }
}

const char* level_fr(uint8_t level) {
  switch (level) {
    case LEVEL_OK: return "Fonctionne bien";
    case LEVEL_WARN: return "Quelques problèmes";
    case LEVEL_BAD: return "Fortement perturbé";
    default: return "État inconnu";
  }
}

void clean_name(char* s) {
  // keep ASCII and Latin-1/Latin Extended-A/B (U+00A0..U+024F); drop the rest (emoji, flags, symbols)
  unsigned char* r = (unsigned char*)s;
  char* w = s;
  while (*r) {
    int len = *r < 0x80 ? 1 : *r >= 0xF0 ? 4 : *r >= 0xE0 ? 3 : *r >= 0xC0 ? 2 : 1;
    unsigned cp = len == 2 && r[1] ? ((r[0] & 0x1F) << 6) | (r[1] & 0x3F) : 0;
    bool keep = (len == 1 && *r >= 0x20 && *r < 0x80) || (len == 2 && cp >= 0xA0 && cp <= 0x24F);
    for (int i = 0; i < len; i++) {
      if (!r[i]) { len = i; break; }
      if (keep) *w++ = (char)r[i];
    }
    r += len ? len : 1;
  }
  *w = 0;
  // trim and collapse spaces
  char* o = s;
  for (char* p = s; *p; p++)
    if (*p != ' ' || (o > s && o[-1] != ' ')) *o++ = *p;
  while (o > s && o[-1] == ' ') o--;
  *o = 0;
}
}  // namespace netdata
