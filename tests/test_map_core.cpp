// Map logic: Mercator maths, bundle format, QOI decoder on a real Brussels tile, parsers.
// SOURCES: src/apps/map/map_core.cpp
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include "apps/map/map_core.h"

using namespace mapcore;

// tests/run.sh passes this file's absolute path: the fixtures sit next to it in sim/fixtures.
static std::string slurp(const char* rel) {
  std::string path = __FILE__;
  path = path.substr(0, path.rfind("/tests/")) + "/sim/fixtures" + rel;
  std::string s;
  FILE* f = fopen(path.c_str(), "rb");
  assert(f);
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
  fclose(f);
  return s;
}

static void mercator() {
  // same tile as the server side (tests/test_device_tiles.py) and OpenStreetMap
  assert((int)(lon_to_x(4.3528, 16) / TILE) == 33560);
  assert((int)(lat_to_y(50.8466, 16) / TILE) == 21984);
  assert(fabs(x_to_lon(lon_to_x(4.3528, 14), 14) - 4.3528) < 1e-9);
  assert(fabs(y_to_lat(lat_to_y(50.8466, 14), 14) - 50.8466) < 1e-9);
  assert(fabs(meters_per_pixel(0, 0) - 156543.03392) < 1e-6);
  assert(fabs(distance_m(50.8466, 4.3528, 50.8466 + 1.0 / 60, 4.3528) - 1853) < 5);   // one arc minute
  char label[16];
  int px = scale_bar(50.85, 16, 80, label, sizeof label);   // 1.5 m/px -> 100 m in 66 px
  assert(!strcmp(label, "100 m") && px > 60 && px <= 80);
  px = scale_bar(50.85, 10, 80, label, sizeof label);
  assert(!strcmp(label, "5 km") && px <= 80);
  Range r = bundles_in(4.35, 50.84, 4.36, 50.85, 16);
  assert(r.bx0 == 8389 && r.bx1 == 8390 && r.by0 == 5495 && r.by1 == 5496 && range_count(r) == 4);
  char path[64];
  bundle_path(path, sizeof path, 16, 8390, 5496);
  assert(!strcmp(path, "/maps/chirp-dark/16/8390/5496.bmt"));
  assert(bundle_slot(33561, 21984) == 1 && bundle_slot(33560, 21987) == 12);
}

static void qoi_small() {
  // 3x2: explicit RGB, a run of 2, an index hit, a diff, a luma; then the end marker
  const uint8_t img[] = {'q', 'o', 'i', 'f', 0, 0, 0, 3, 0, 0, 0, 2, 3, 0,
                         0xFE, 200, 100, 50,      // (200,100,50)
                         0xC1,                    // run of 2
                         0xFE, 10, 20, 30,        // (10,20,30)
                         0, 0, 0, 0, 0, 0, 0, 1};
  // index hit for (200,100,50): hash (200*3+100*5+50*7+255*11)%64
  uint8_t data[64];
  size_t n = 0;
  memcpy(data, img, 14 + 4 + 1 + 4);
  n = 14 + 4 + 1 + 4;
  data[n++] = (200 * 3 + 100 * 5 + 50 * 7 + 255 * 11) % 64;   // index
  data[n++] = 0x40 | (1 + 2) << 4 | (0 + 2) << 2 | (-1 + 2);   // diff +1, 0, -1 -> (201,100,49)
  memcpy(data + n, img + 23, 8);
  n += 8;
  Qoi q;
  assert(qoi_begin(q, data, n) && q.w == 3 && q.h == 2);
  uint16_t out[6];
  assert(qoi_decode(q, out, 6) == QoiStatus::Done);
  auto c = [](int r, int g, int b) { return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); };
  assert(out[0] == c(200, 100, 50) && out[1] == out[0] && out[2] == out[0]);
  assert(out[3] == c(10, 20, 30) && out[4] == c(200, 100, 50) && out[5] == c(201, 100, 49));
  // truncated stream is an error, not a read past the end
  assert(qoi_begin(q, data, n - 3));
  assert(qoi_decode(q, out, 6) == QoiStatus::Error);
}

static void real_bundle() {
  std::string b = slurp("/sd/maps/chirp-dark/16/8390/5496.bmt");
  const uint8_t* d = (const uint8_t*)b.data();
  assert(bundle_valid(d, b.size(), 16, 8390, 5496));
  assert(!bundle_valid(d, b.size(), 15, 8390, 5496));
  assert(!bundle_valid(d, BUNDLE_HEADER - 1, 16, 8390, 5496));
  uint32_t off, len;
  assert(bundle_entry(d, bundle_slot(33560, 21984), b.size(), off, len) && len > 1000);
  // decode in slices and in one go: same pixels
  uint16_t* a = (uint16_t*)malloc(TILE * TILE * 2);
  uint16_t* s = (uint16_t*)malloc(TILE * TILE * 2);
  Qoi q;
  assert(qoi_begin(q, d + off, len) && q.w == TILE && q.h == TILE);
  assert(qoi_decode(q, a, TILE * TILE) == QoiStatus::Done);
  assert(qoi_begin(q, d + off, len));
  QoiStatus st;
  int passes = 0;
  while ((st = qoi_decode(q, s, 7000)) == QoiStatus::More) passes++;
  assert(st == QoiStatus::Done && passes == 9 && memcmp(a, s, TILE * TILE * 2) == 0);
  // a dark basemap: the first pixel is a zinc grey, not black or garbage
  assert(a[0] != 0 && (a[0] >> 11) < 8);
  // damaged bundle: entry outside the file
  std::string bad = b;
  bad[20 + 8 * 5] = (char)0xFF, bad[21 + 8 * 5] = (char)0xFF, bad[22 + 8 * 5] = (char)0xFF;
  assert(!bundle_valid((const uint8_t*)bad.data(), bad.size(), 16, 8390, 5496));
  // cut short and zero-filled past 64 KB, as the old HTTP reader did
  assert(b.size() > 65536 && qoi_complete(d + off, len));
  std::string cut = b;
  memset(&cut[65536], 0, cut.size() - 65536);
  assert(!bundle_valid((const uint8_t*)cut.data(), cut.size(), 16, 8390, 5496));
  free(a);
  free(s);
}

static void trail() {
  const char* csv = "ts,lat,lon,heard_count,best_snr\n"
                    "1797600000,50.8466,4.3528,3,6.5\n"
                    "1797600010,50.8470,4.3531,0,\n"
                    "garbage line\n"
                    "1797600015,abc,4.35,1,2\n"
                    "1797600020,0,0,1,1\n"   // no fix: dropped
                    "1797600030,50.8475,4.3540,1,-11.25,DISC,-97,extra columns from a newer writer\n"
                    "1797600040,50.8476,4.35";   // torn: still being written
  TrailPoint p[8];
  int n = parse_trail(csv, strlen(csv), p, 8);
  assert(n == 3);
  assert(p[0].heard == 3 && p[0].snr == 7 && p[0].ts == 1797600000 && !p[0].joined);
  assert(p[1].heard == 0 && p[1].snr == NO_SNR && fabsf(p[1].lat - 50.8470f) < 1e-4 && p[1].joined);
  assert(p[2].snr == -11 && p[2].ts == 1797600030 && p[2].joined);
  assert(trail_level(p[0]) == 3 && trail_level(p[1]) == 0 && trail_level(p[2]) == 1);
  // keeps the most recent points, in order; the first kept point starts a line
  n = parse_trail(csv, strlen(csv), p, 2);
  assert(n == 2 && p[0].ts == 1797600010 && p[1].ts == 1797600030 && !p[0].joined && p[1].joined);
  // header only, empty, a lone torn line
  assert(parse_trail("ts,lat,lon,heard_count,best_snr\n", 32, p, 8) == 0);
  assert(parse_trail("", 0, p, 8) == 0);
  assert(parse_trail("1797600000,50.8466,4.3528,3,6.5", 31, p, 8) == 0);
  // heard with no SNR measured: the middle level; a row without heard_count is not a ping
  const char* mid = "1,50.8,4.3,2,\n2,50.8,4.3\n3,50.8,4.3,1,200\n4,50.8,4.3,1,-300\n";
  n = parse_trail(mid, strlen(mid), p, 8);
  assert(n == 3 && trail_level(p[0]) == 2 && p[1].snr == 127 && p[2].snr == -127 && trail_level(p[2]) == 1);
  // a line breaks past 10 minutes or 2 km
  const char* gaps = "1000,50.8466,4.3528,1,0\n"
                     "1601,50.8467,4.3528,1,0\n"    // 601 s later
                     "1700,50.8467,4.3528,1,0\n"
                     "1710,50.8700,4.3528,1,0\n"    // 2.6 km north
                     "1720,50.8800,4.3528,1,0\n";   // 1.1 km on
  n = parse_trail(gaps, strlen(gaps), p, 8);
  assert(n == 5 && !p[1].joined && p[2].joined && !p[3].joined && p[4].joined);
  // a full session: 2000 rows of about 46 bytes, the file the wardrive app caps at
  std::string big = "ts,lat,lon,heard_count,best_snr\n";
  char row[96];
  for (int i = 0; i < 2000; i++) {
    snprintf(row, sizeof row, "%u,%.6f,%.6f,%d,%s\n", 1797600000u + i * 10, 50.80 + i * 1e-4, 4.30 + i * 1e-4, i % 4,
             i % 4 ? "-3.25" : "");
    big += row;
  }
  TrailPoint* q = (TrailPoint*)malloc(sizeof(TrailPoint) * 4000);
  n = parse_trail(big.data(), big.size(), q, 4000);
  assert(n == 2000 && q[1999].ts == 1797600000u + 19990 && q[1999].heard == 3 && q[1999].snr == -3);
  for (int i = 1; i < n; i++) assert(q[i].joined);
  n = parse_trail(big.data(), big.size(), q, 1500);   // smaller buffer: the newest 1500
  assert(n == 1500 && q[0].ts == 1797600000u + 5000 && q[1499].ts == 1797600000u + 19990);
  // appending in pieces, as a live session grows the file, gives the same points as one read
  TrailPoint* r = (TrailPoint*)malloc(sizeof(TrailPoint) * 4000);
  size_t off = 0, used;
  int m = 0;
  for (size_t cut = 1000; off < big.size(); cut += 777) {   // pieces end mid-row: the torn tail waits
    size_t to = cut < big.size() ? cut : big.size();
    m = trail_append(r, m, 4000, big.data() + off, to - off, &used);
    off += used;
  }
  assert(off == big.size() && m == 2000);
  n = parse_trail(big.data(), big.size(), q, 4000);
  for (int i = 0; i < n; i++) assert(!memcmp(&q[i], &r[i], sizeof(TrailPoint)));
  // a full buffer drops its oldest points as rows arrive, and the new first point starts no line
  off = 0; m = 0;
  for (size_t cut = 5000; off < big.size(); cut += 3000) {
    size_t to = cut < big.size() ? cut : big.size();
    m = trail_append(r, m, 1500, big.data() + off, to - off, &used);
    off += used;
  }
  assert(m == 1500 && r[0].ts == 1797600000u + 5000 && r[1499].ts == 1797600000u + 19990 && !r[0].joined);
  for (int i = 1; i < m; i++) assert(r[i].joined && r[i].ts == r[i - 1].ts + 10);
  // the first appended row joins the last one already there; a torn row is left for the next call
  m = trail_append(r, 0, 8, gaps, strlen(gaps), &used);
  assert(m == 5 && used == strlen(gaps));
  const char* more = "1730,50.8801,4.3528,1,0\n1740,50.88";
  m = trail_append(r, m, 8, more, strlen(more), &used);
  assert(m == 6 && r[5].joined && r[5].ts == 1730 && used == 24);
  free(r);
  free(q);
  // fit: 1 km at zoom 22 is ~ 2^22 * 256 / 40075 km * 1.58 = 42000 units
  assert(fit_zoom(0, 0, 280, 180, 16) == 16);
  assert(fit_zoom(42000, 42000, 280, 180, 16) == 14);   // 164 px at z14, 328 at z15
  assert(fit_zoom(1u << 30, 1u << 30, 280, 180, 16) == MIN_Z);
}

static void nodes() {
  std::string j = slurp("/bemeshlink.app/api/v1/nodes");
  Node out[200];
  int next = 7;
  int n = parse_nodes(j.data(), j.size(), out, 200, next);
  assert(n == 60 && next == -1);  // the shared fixture, also read by the network app
  assert(!strcmp(out[0].name, "BE-BRU-Dansaert") && out[0].status == NS_UP && !out[0].room);
  bool accent = false;
  for (int i = 0; i < n; i++) accent |= strstr(out[i].name, "B\xC3\xA9" "codok") != nullptr;
  assert(accent);
  const char* page = "{\"data\":{\"items\":[{\"pk\":\"0a1B2c3d\",\"name\":\"Toit \\u00e9toile tr\\u00e8s long nom qui d\\u00e9passe\","
                     "\"type\":\"room\",\"lat\":50.5,\"lon\":4.5,\"status\":\"likely-down\",\"spark\":[1,2,{\"x\":null}]},"
                     "{\"pk\":\"ff\",\"name\":\"Sans position\",\"lat\":null,\"lon\":null,\"status\":\"up\"}],"
                     "\"total\":3,\"next_offset\":200}}";
  n = parse_nodes(page, strlen(page), out, 200, next);
  assert(n == 1 && next == 200 && out[0].room && out[0].status == NS_DOWN);
  assert(out[0].key[0] == 0x0a && out[0].key[1] == 0x1b && out[0].key[3] == 0x3d);
  assert(sizeof out[0].key == 32);   // the whole key: the map opens the repeater's sheet with it
  assert(strlen(out[0].name) < sizeof out[0].name && !strncmp(out[0].name, "Toit \xC3\xA9toile", 11));
  // truncated JSON or a captive portal page: no crash, and not mistaken for an empty list
  assert(parse_nodes(page, 60, out, 200, next) == -1);
  assert(parse_nodes("<html>login</html>", 18, out, 200, next) == -1);
  assert(parse_nodes("{\"error\":\"x\"}", 13, out, 200, next) == -1);
  const char* none = "{\"data\":{\"items\":[],\"next_offset\":null}}";
  assert(parse_nodes(none, strlen(none), out, 200, next) == 0 && next == -1);
  // out-of-range positions from the network are dropped
  const char* bad = "{\"data\":{\"items\":[{\"name\":\"x\",\"lat\":1e39,\"lon\":4},{\"name\":\"y\",\"lat\":50,\"lon\":-400}]}}";
  assert(parse_nodes(bad, strlen(bad), out, 200, next) == 0);
}

static void manifest() {
  std::string j = slurp("/bemeshlink.app/tiles/device/manifest.json");
  Region r[8];
  int n = parse_manifest(j.data(), j.size(), r, 8);
  assert(n == 4 && !strcmp(r[0].id, "bruxelles") && !strcmp(r[0].name, "Bruxelles"));
  assert(r[0].minz == 10 && r[0].maxz == 16 && r[0].zoom[16].bundles == 169 && r[0].zoom[16].kbytes > 1000);
  assert(fabsf(r[3].west - 2.54f) < 1e-4 && fabsf(r[3].north - 51.51f) < 1e-4);
  // an inverted box or a zoom range below MIN_Z is skipped
  const char* bad = "{\"regions\":[{\"id\":\"a\",\"bbox\":[5,50,4,51],\"minzoom\":8,\"maxzoom\":12},"
                    "{\"id\":\"b\",\"bbox\":[4,50,5,51],\"minzoom\":0,\"maxzoom\":12},"
                    "{\"id\":\"c\",\"bbox\":[4,50,5,51],\"minzoom\":8,\"maxzoom\":12}]}";
  n = parse_manifest(bad, strlen(bad), r, 8);
  assert(n == 1 && !strcmp(r[0].id, "c"));
}

int main() {
  mercator();
  qoi_small();
  real_bundle();
  trail();
  nodes();
  manifest();
  printf("map_core ok\n");
  return 0;
}
