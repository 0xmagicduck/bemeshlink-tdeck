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

long parse_nodes_page(const char* body, size_t n, float lat, float lon, Nearby& out) {
  jr::V d = jr::get(jr::parse(body, n), "data");
  jr::V items = jr::get(d, "items");
  if (!items) return -2;
  for (jr::V it; jr::next(items, it);) {
    if (!jr::str_eq(jr::get(it, "type"), "repeater")) continue;
    uint8_t st = status_of(jr::get(it, "status"));
    if (st == ST_RETIRED) continue;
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
  snprintf(out, n, "%.*f", decimals, v);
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
