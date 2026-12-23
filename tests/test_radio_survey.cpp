// SOURCES: src/apps/radio/survey_core.cpp src/apps/radio/radio_core.cpp
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "apps/radio/survey_core.h"

using namespace radio;

static void scan() {
  Scan s;
  uint8_t a[32] = {1}, b[32] = {2}, c[32] = {3};
  assert(s.add(a, 8, -5, -90));          // strong here, but it barely hears us
  assert(s.add(b, 3, 4, -100));
  assert(s.add(c, 9, 7, 0));
  assert(!s.add(c, 9, 7, 0));            // a second answer from the same key
  assert(s.n == 3 && s.hit[0].key[0] == 3 && s.hit[1].key[0] == 2 && s.hit[2].key[0] == 1);
  assert(s.find(b) && s.find(b)->weakest() == 3);
  for (int i = 0; i < 20; i++) {
    uint8_t k[32] = {(uint8_t)(10 + i)};
    s.add(k, -10, -10, 0);
  }
  assert(s.n == Scan::N && s.hit[0].key[0] == 3);
  uint8_t top[32] = {99};
  assert(s.add(top, 12, 12, 0) && s.n == Scan::N && s.hit[0].key[0] == 99);
}

static void neighbours() {
  Neighbours nb;
  uint8_t a[1] = {0x4e}, b[2] = {0x4e, 0x1a};
  nb.note(a, 1, 2, -90, 1000);
  nb.note(a, 1, 6, -80, 2000);
  nb.note(b, 2, 9, -70, 3000);           // a 2-byte id stays its own entry
  assert(nb.count() == 2);
  int idx[8];
  assert(nb.ranked(idx, 8) == 2);
  const Neighbour& first = nb.e[idx[0]];
  assert(first.id_len == 1 && first.count == 2 && first.mean() == 4 && first.best == 6 && first.last == 6);
  assert(first.filled == 2 && first.sample(0) == 2 && first.sample(1) == 6);
  for (int i = 0; i < 40; i++) nb.note(a, 1, (float)i, -80, 4000 + i);
  assert(first.filled == Neighbour::HIST && first.sample(Neighbour::HIST - 1) == 31.75f);   // clamped to int8
  assert(first.sample(0) == 8);
  for (int i = 0; i < Neighbours::N + 5; i++) {
    uint8_t id[2] = {0x80, (uint8_t)i};
    nb.note(id, 2, 0, -100, 10000 + i);
  }
  assert(nb.count() == Neighbours::N);   // the oldest went first
  assert(nb.ranked(idx, 3) == 3);
  nb.note(a, 0, 1, 1, 1);                // no id: ignored
  assert(nb.count() == Neighbours::N);
}

static void day() {
  static Day d;
  const uint32_t q = Day::SLOT_MS;
  d.tx_total(0, 500);                    // first reading only sets the baseline
  d.noise(1000, -117);
  d.rx(2000, -90, 4, 9000);
  d.rx(3000, -100, 2, 9000);
  d.tx_total(4000, 9500);
  DayPoint p = d.at(q / 2, Day::SLOTS - 1);
  assert(p.seen && p.has_rx && p.has_noise && p.packets == 2 && p.rssi == -95 && p.snr == 3 && p.noise == -117);
  assert(fabsf(p.load_pct - 27000 * 100.0f / (q / 2)) < 0.01f);   // the running slot counts elapsed time only
  d.noise(q + 1000, 0);                  // a quiet, uncalibrated quarter still counts as listened
  d.noise(2 * q + 1000, -101);
  DayStats s = d.stats(2 * q + 61000);
  assert(s.slots == 3 && s.packets == 2 && s.peak_ago == 2);
  assert(s.noise_min == -117 && s.noise_max == -101 && s.noise_avg == -109);
  assert(fabsf(s.load_peak - 3.0f) < 0.01f && fabsf(s.load_avg - 1.0f) < 0.01f);
  assert(!d.at(2 * q, 0).seen);          // before boot
  assert(d.stats(200 * q).slots == 0);   // older than 24 h
}

static void capture() {
  uint8_t f[] = {0x11, 0x02, 0xA3, 0x5F, 0xDE, 0xAD};
  char l[CAPTURE_LINE];
  int n = capture_line(l, sizeof l, 1797600000u, -91.4f, 6.25f, f, sizeof f);
  assert(n > 0 && !strcmp(l, "1797600000,-91,6.25,6,4,1,2,a3>5f,1102a35fdead\n"));
  uint8_t bad[] = {0x11, 0xC1, 0xAA};
  capture_line(l, sizeof l, 1, -91, 1, bad, sizeof bad);
  assert(!strcmp(l, "1,-91,1.00,3,,,,,11c1aa\n"));
  uint8_t big[255] = {0x15, 0x3F};       // longest frame, 63 hops
  assert(capture_line(l, sizeof l, 4294967295u, -120, -20, big, sizeof big) > 0);
  assert(capture_line(l, 20, 1, 0, 0, f, sizeof f) == 0);
}

static void names(const uint8_t* id, int, char* out, size_t n) { snprintf(out, n, id[0] == 3 ? "Ato\"mium" : ""); }

static void report() {
  Scan s;
  uint8_t c[32] = {3}, me[32] = {0xab, 0xcd};
  s.add(c, 6.5f, 5.25f, -91);
  Neighbours nb;
  nb.note(c, 1, 3, -95, 1000);
  static Day d;
  d.noise(1000, -117);
  d.rx(2000, -90, 4, 30000);
  ReportInfo in{"T-Deck", me, 1797600000u, true, 50.84660, 4.35280, 869.618f, 62.5f, 8, 8, 22, 3600, 12, 0.5f, "Flagey", 20, 18};
  std::string j = report_json(in, s, nb, d, 60000, names);
  assert(j.find("\"public_key\":\"abcd00") != std::string::npos);
  assert(j.find("\"name\":\"Ato\\\"mium\"") != std::string::npos);
  assert(j.find("\"snr_there\":5.25,\"rssi_here\":-91") != std::string::npos);
  assert(j.find("\"link_test\":{\"name\":\"Flagey\",\"sent\":20,\"ok\":18}") != std::string::npos);
  assert(j.find("\"day\":[\n[0,50.00,1,-117,-90,4.0]]") != std::string::npos);

  char m[130];
  report_message(m, sizeof m, s, "BE-BRU-Atomium RPT", 1, d.stats(60000));
  assert(!strncmp(m, "Relevé BeMeshLink : 1 répéteur m'entend, le mieux BE-BRU-Atomium RPT", 60));
  Scan none;
  report_message(m, sizeof m, none, nullptr, 3, d.stats(60000));
  assert(!strcmp(m, "Relevé BeMeshLink : 3 relais entendus. Bruit -117 dBm, canal 50,0 % sur 1 h."));
  // a long repeater name is shortened so the figures at the end still go out
  report_message(m, sizeof m, s, "BE-BRU-Schaerbeek-Toit RPT \xC3\xA9\xC3\xA9\xC3\xA9", 1, d.stats(60000));
  assert(strlen(m) < sizeof m && strstr(m, "le mieux BE-BRU-S"));
  assert(strstr(m, "canal 50,0 % sur 1 h.") && strstr(m, "(SNR 5,2/6,5 dB)"));
  // cut between characters, never inside one
  for (size_t max = 1; max < 40; max++) {
    char t[40];
    int n = report_message(t, max, none, nullptr, 3, d.stats(60000));
    assert(n < (int)max && (int)strlen(t) == n);
    assert(!n || (uint8_t)t[n - 1] != 0xC3);
  }
}

int main() {
  scan();
  neighbours();
  day();
  capture();
  report();
  puts("radio survey ok");
}
