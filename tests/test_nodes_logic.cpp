// SOURCES: src/apps/nodes/nodes_logic.cpp
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "apps/nodes/nodes_logic.h"

using namespace nodes;
using mesh_api::Contact;

static Contact mk(const char* name, uint8_t type, uint32_t heard, double lat = 0, double lon = 0, bool fav = false, uint8_t k0 = 0) {
  Contact c;
  memset(&c, 0, sizeof c);
  snprintf(c.name, sizeof c.name, "%s", name);
  c.type = type; c.last_heard = heard; c.favourite = fav;
  c.lat_e6 = (int32_t)(lat * 1e6); c.lon_e6 = (int32_t)(lon * 1e6);
  c.pub_key[0] = k0;
  return c;
}

static void test_format() {
  char b[48];
  uint32_t now = 1797600000;
  fmt_ago(now, now - 10, b, sizeof b); assert(!strcmp(b, "à l’instant"));
  fmt_ago(now, now - 300, b, sizeof b); assert(!strcmp(b, "il y a 5 min"));
  fmt_ago(now, now - 3 * 3600, b, sizeof b); assert(!strcmp(b, "il y a 3 h"));
  fmt_ago(now, now - 30 * 3600, b, sizeof b); assert(!strcmp(b, "hier"));
  fmt_ago(now, now - 4 * 86400, b, sizeof b); assert(!strcmp(b, "il y a 4 j"));
  fmt_ago(now, 0, b, sizeof b); assert(!strcmp(b, ""));
  fmt_ago(1000, 900, b, sizeof b); assert(!strcmp(b, ""));   // clock not set
  fmt_duration(45, b, sizeof b); assert(!strcmp(b, "45 s"));
  fmt_duration(3 * 86400 + 4 * 3600 + 5, b, sizeof b); assert(!strcmp(b, "3 j 4 h"));
  fmt_duration(5 * 3600 + 12 * 60, b, sizeof b); assert(!strcmp(b, "5 h 12 min"));
  fmt_distance(847, b, sizeof b); assert(!strcmp(b, "850 m"));
  fmt_distance(1240, b, sizeof b); assert(!strcmp(b, "1,2 km"));
  fmt_distance(9960, b, sizeof b); assert(!strcmp(b, "10 km"));
  fmt_distance(24400, b, sizeof b); assert(!strcmp(b, "24 km"));
  assert(!strcmp(path_label(-1, b, sizeof b), "Diffusion"));
  assert(!strcmp(path_label(0, b, sizeof b), "Direct"));
  assert(!strcmp(path_label(1, b, sizeof b), "1 saut"));
  assert(!strcmp(path_label(3, b, sizeof b), "3 sauts"));
  initials("Marie (Ixelles)", b, sizeof b); assert(!strcmp(b, "MI"));
  initials("tom leuven", b, sizeof b); assert(!strcmp(b, "TL"));
  initials("Sophie", b, sizeof b); assert(!strcmp(b, "S"));
  initials("  ", b, sizeof b); assert(!strcmp(b, "?"));
  initials("Éric Ötzi", b, sizeof b); assert(!strcmp(b, "ÉÖ"));
  uint8_t k[32];
  for (int i = 0; i < 32; i++) k[i] = (uint8_t)(0xA0 + i);
  fingerprint(k, b, sizeof b); assert(!strcmp(b, "a0a1 a2a3 a4a5 a6a7"));
  char hex[65];
  to_hex(k, 32, hex);
  uint8_t back[32];
  assert(from_hex(hex, back, 32) && !memcmp(back, k, 32));
  assert(!from_hex("zz", back, 1));
}

static void test_geo() {
  // Grand-Place -> Flagey: about 2.6 km to the south-east.
  double d = distance_m(50.8466, 4.3528, 50.8275, 4.3720);
  assert(d > 2400 && d < 2700);
  double b = bearing_deg(50.8466, 4.3528, 50.8275, 4.3720);
  assert(b > 120 && b < 160);
  assert(!strcmp(cardinal(b), "SE"));
  assert(!strcmp(cardinal(0), "N") && !strcmp(cardinal(359), "N") && !strcmp(cardinal(270), "O"));
  assert(!strcmp(cardinal_long(225), "sud-ouest"));
  assert(bearing_deg(50, 4, 51, 4) < 0.01);
}

static void test_select() {
  Contact all[6] = {
    mk("Marie (Ixelles)", 1, 100, 50.8333, 4.3667, true, 0x11),
    mk("BE-BRU-Atomium RPT", 2, 300, 50.8949, 4.3415, false, 0xa3),
    mk("Élodie", 1, 50, 0, 0, false, 0x22),
    mk("Room Bxl Mesh", 3, 200, 50.85, 4.35, false, 0x33),
    mk("Météo Uccle", 4, 10, 50.79, 4.36, true, 0x44),
    mk("BE-BRU-Flagey RPT", 2, 250, 50.8275, 4.3720, false, 0x55),
  };
  uint16_t out[6];
  Origin me{true, 50.8466, 4.3528};
  int n = select(all, 6, F_ALL, "", S_RECENT, me, out);
  assert(n == 6 && out[0] == 1 && out[1] == 5 && out[5] == 4);
  n = select(all, 6, F_REPEATER, "", S_NAME, me, out);
  assert(n == 2 && out[0] == 1 && out[1] == 5);
  n = select(all, 6, F_FAV, nullptr, S_RECENT, me, out);
  assert(n == 2 && out[0] == 0);
  n = select(all, 6, F_ROOM, "", S_RECENT, me, out);
  assert(n == 1 && out[0] == 3);
  n = select(all, 6, F_SENSOR, "", S_RECENT, me, out);
  assert(n == 1 && out[0] == 4);
  // Distance: Room (0.4 km) first, no position last.
  n = select(all, 6, F_ALL, "", S_DISTANCE, me, out);
  assert(n == 6 && out[0] == 3 && out[5] == 2);
  // Search ignores the filter, folds accents and case, matches a key prefix.
  n = select(all, 6, F_SENSOR, "elod", S_RECENT, me, out);
  assert(n == 1 && out[0] == 2);
  n = select(all, 6, F_ALL, "METEO", S_RECENT, me, out);
  assert(n == 1 && out[0] == 4);
  n = select(all, 6, F_ALL, "a3", S_RECENT, me, out);
  assert(n == 1 && out[0] == 1);
  n = select(all, 6, F_ALL, "rpt", S_NAME, me, out);
  assert(n == 2);
  // Name sort folds accents: Élodie sorts with E.
  n = select(all, 6, F_ALL, "", S_NAME, me, out);
  assert(out[0] == 1 && out[1] == 5 && out[2] == 2 && out[3] == 0);
}

static void test_select_350() {
  const int N = 350;
  Contact* all = (Contact*)calloc(N, sizeof(Contact));
  srand(7);
  for (int i = 0; i < N; i++)
    all[i] = mk("Node", (uint8_t)(1 + i % 4), 1797600000u - (uint32_t)(rand() % 864000),
                50.5 + (rand() % 1000) / 1000.0, 4 + (rand() % 1000) / 1000.0, i % 9 == 0, (uint8_t)i);
  for (int i = 0; i < N; i++) snprintf(all[i].name, 32, "BE-%03d %c", (i * 37) % N, 'a' + i % 26);
  uint16_t out[N];
  Origin me{true, 50.85, 4.35};
  clock_t t0 = clock();
  for (int s = 0; s < S_COUNT; s++)
    for (int f = 0; f < F_COUNT; f++) {
      int n = select(all, N, (Filter)f, "", (Sort)s, me, out);
      assert(n > 0 && n <= N);
      for (int k = 1; k < n && s == S_RECENT; k++) assert(all[out[k - 1]].last_heard >= all[out[k]].last_heard);
    }
  double ms = (clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
  printf("select 15 x 350 contacts: %.1f ms (host, ASan)\n", ms);
  assert(select(all, N, F_ALL, "be-1", S_NAME, me, out) > 0);
  free(all);
}

static void test_uri() {
  uint8_t k[32];
  for (int i = 0; i < 32; i++) k[i] = (uint8_t)i;
  char u[200];
  int n = contact_uri("Arborisis T-Deck", k, 1, u, sizeof u);
  assert(n > 0);
  assert(!strcmp(u, "meshcore://contact/add?name=Arborisis+T-Deck&public_key="
                    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f&type=1"));
  contact_uri("Café & co", k, 2, u, sizeof u);
  assert(strstr(u, "name=Caf%C3%A9+%26+co&") && strstr(u, "&type=2"));
  assert(contact_uri("x", k, 1, u, 20) == -1);
}

static void put16(uint8_t* p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = v >> (8 * i); }

static void test_status() {
  uint8_t d[56] = {0};
  put16(d, 4012); put16(d + 2, 1); put16(d + 4, (uint16_t)-112); put16(d + 6, (uint16_t)-87);
  put32(d + 8, 51234); put32(d + 12, 20111); put32(d + 16, 3605); put32(d + 20, 3 * 86400 + 7200);
  put32(d + 24, 15000); put32(d + 28, 5111); put32(d + 32, 40000); put32(d + 36, 11234);
  put16(d + 40, 2); put16(d + 42, (uint16_t)(int16_t)-22); put16(d + 44, 12); put16(d + 46, 345);
  put32(d + 48, 9000); put32(d + 52, 77);
  RemoteStatus s;
  assert(parse_status(d, 56, s));
  assert(s.batt_mv == 4012 && s.noise_floor == -112 && s.last_rssi == -87);
  assert(s.n_recv == 51234 && s.n_sent == 20111 && s.air_secs == 3605 && s.uptime_secs == 3 * 86400 + 7200);
  assert(s.recv_direct == 11234 && s.err_events == 2 && s.last_snr == -5.5f && s.flood_dups == 345);
  assert(s.repeater_ext && !s.room_ext && s.rx_air_secs == 9000 && s.recv_errors == 77);
  put16(d + 48, 42); put16(d + 50, 40);
  assert(parse_status(d, 52, s) && s.room_ext && !s.repeater_ext && s.posted == 42 && s.post_push == 40);
  assert(!parse_status(d, 47, s));
}

static void test_trace() {
  uint8_t dest[32];
  for (int i = 0; i < 32; i++) dest[i] = (uint8_t)(0xD0 + i);
  uint8_t path[2] = {0xA1, 0xB2};
  uint8_t tp[64];
  int n = trace_path(path, 2, 1, dest, true, tp, sizeof tp);
  assert(n == 5 && tp[0] == 0xA1 && tp[1] == 0xB2 && tp[2] == 0xD0 && tp[3] == 0xB2 && tp[4] == 0xA1);
  n = trace_path(path, 2, 1, dest, false, tp, sizeof tp);   // A B A: B turns it around
  assert(n == 3 && tp[0] == 0xA1 && tp[1] == 0xB2 && tp[2] == 0xA1);
  assert(trace_path(path, 1, 1, dest, false, tp, sizeof tp) == 1);
  assert(trace_path(path, 0, 1, dest, false, tp, sizeof tp) == 0);
  assert(trace_path(path, 0, 1, dest, true, tp, sizeof tp) == 1);
  uint8_t path3[6] = {1, 2, 3, 4, 5, 6};   // 3-byte hashes are traced as 2-byte entries
  n = trace_path(path3, 2, 3, dest, true, tp, sizeof tp);
  assert(n == 10 && tp[0] == 1 && tp[1] == 2 && tp[2] == 4 && tp[3] == 5 && tp[4] == 0xD0 && tp[9] == 2);

  // On-air frame: header (TRACE, direct), 5 SNR bytes, tag, auth, flags, 5 hashes.
  uint32_t tag = 0xC0FFEE11;
  uint8_t raw[64];
  int i = 0;
  raw[i++] = (9 << 2) | 2;
  raw[i++] = 5;
  int8_t snr[5] = {28, 12, -8, 20, 32};
  memcpy(raw + i, snr, 5); i += 5;
  put32(raw + i, tag); i += 4;
  put32(raw + i, 0); i += 4;
  raw[i++] = 0;
  memcpy(raw + i, "\xA1\xB2\xD0\xB2\xA1", 5); i += 5;
  TraceResult r;
  assert(parse_trace(raw, i, tag, 6.5f, r));
  assert(r.hops == 5 && r.hash_bytes == 1 && r.hashes[2] == 0xD0);
  assert(r.snr[0] == 7.0f && r.snr[2] == -2.0f && r.snr[5] == 6.5f);
  assert(!parse_trace(raw, i, tag + 1, 0, r));   // other tag
  {   // 8-byte entries (flags 3): never ours, refused before they overrun hashes[]
    uint8_t big[32] = {(9 << 2) | 2, 1, 20};
    put32(big + 3, tag); put32(big + 7, 0); big[11] = 3;
    assert(!parse_trace(big, 12 + 8, tag, 0, r));
  }
  raw[1] = 3;                                    // still on its way (heard mid-route)
  uint8_t mid[64];
  memcpy(mid, raw, 2); memcpy(mid + 2, snr, 3); memcpy(mid + 5, raw + 7, i - 7);
  assert(!parse_trace(mid, i - 2, tag, 0, r));
  raw[0] = (4 << 2) | 1;                         // advert, flood
  assert(!parse_trace(raw, i, tag, 0, r));
}

static void test_lpp() {
  const uint8_t d[] = {1, 116, 0x01, 0x92, 1, 103, 0xFF, 0x9C, 2, 104, 97,
                       3, 136, 0x07, 0xC2, 0x32, 0x00, 0xAA, 0x08, 0x00, 0x15, 0xE0, 0, 0, 0, 0, 0};
  Reading r[8];
  assert(parse_lpp(d, sizeof d, r, 8) == 4);
  char l[40], v[40];
  format_reading(r[0], l, sizeof l, v, sizeof v);
  assert(!strcmp(l, "Batterie") && !strcmp(v, "4,02 V"));
  format_reading(r[1], l, sizeof l, v, sizeof v);
  assert(!strcmp(v, "-10,0 °C"));
  format_reading(r[2], l, sizeof l, v, sizeof v);
  assert(!strcmp(l, "Humidité (canal 2)") && !strcmp(v, "48 %"));
  assert(r[3].type == LPP_GPS_TYPE && r[3].v[0] > 50.8465f && r[3].v[0] < 50.8467f && r[3].v[2] == 56.0f);
  assert(parse_lpp(d, 3, r, 8) == 0);                        // truncated value
  const uint8_t odd[] = {1, 200, 1, 2};
  assert(parse_lpp(odd, sizeof odd, r, 8) == 0);             // unknown type
  assert(parse_lpp(d, sizeof d, r, 2) == 2);                 // capacity
}

int main() {
  test_lpp();
  test_format();
  test_geo();
  test_select();
  test_select_350();
  test_uri();
  test_status();
  test_trace();
  printf("nodes logic ok\n");
  return 0;
}
