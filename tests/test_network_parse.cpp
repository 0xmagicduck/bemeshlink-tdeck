// Réseau app: JSON reader and bemeshlink.app parsers against the simulator fixtures (real responses).
// SOURCES: src/apps/network/jsonr.cpp src/apps/network/netdata.cpp
#include "apps/network/jsonr.h"
#include "apps/network/netdata.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

using namespace netdata;

static std::string fixture(const char* name) {
  std::string root = __FILE__;
  root = root.substr(0, root.rfind("/tests/"));
  std::string path = root + "/sim/fixtures/bemeshlink.app/api/v1/" + name;
  FILE* f = fopen(path.c_str(), "rb");
  assert(f && "fixture missing");
  std::string s;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
  fclose(f);
  return s;
}

// Hostile numbers from the network: out-of-range casts are undefined, so they must be clamped.
static void test_hostile_numbers() {
  const char* doc = "{\"a\": 1e300, \"b\": -1e300}";
  jr::V r = jr::parse(doc, strlen(doc));
  assert(jr::integer(jr::get(r, "a"), 0) == 2147483647L);
  assert(jr::integer(jr::get(r, "b"), 0) < 0);
  const char* heard = "{\"data\": {\"items\": [{\"ts\": -5, \"hops\": -3, \"observer\": \"ab\"}, {\"ts\": 1e30, \"hops\": 1e30, \"observer\": \"ab\"}]}}";
  Heard h = {};
  assert(parse_heard(heard, strlen(heard), h));
  assert(h.last == 0 && h.nobs == 1 && h.obs[0].min_hops == 255);
}

static void test_reader() {
  const char* doc = " {\"a\": [1, 2.5, -3e2, null], \"b\": {\"c\": \"x\\\"y\\u00e9\\ud83d\\ude00\"}, \"d\": true} ";
  jr::V r = jr::parse(doc, strlen(doc));
  assert(r);
  jr::V a = jr::get(r, "a"), v;
  double sum = 0;
  int count = 0, nulls = 0;
  while (jr::next(a, v)) { sum += jr::num(v, 0); count++; nulls += jr::is_null(v); }
  assert(count == 4 && sum == 1 + 2.5 - 300 && nulls == 1);
  char s[32];
  assert(jr::str(jr::path(r, "b.c"), s, sizeof s));
  assert(!strcmp(s, "x\"y\xc3\xa9\xf0\x9f\x98\x80"));
  char small[5];   // room for x"y and half of é: the half is dropped
  jr::str(jr::path(r, "b.c"), small, sizeof small);
  assert(!strcmp(small, "x\"y"));
  assert(!jr::get(r, "missing"));
  assert(jr::num(jr::get(r, "d"), -1) == -1);
  // empty containers and truncated documents
  const char* empty = "{\"items\":[],\"o\":{}}";
  jr::V e = jr::parse(empty, strlen(empty)), it;
  assert(!jr::next(jr::get(e, "items"), it) && !jr::get(jr::get(e, "o"), "x"));
  const char* cut = "{\"data\":{\"items\":[{\"a\":1},{\"a\":";
  assert(!jr::parse(cut, strlen(cut)));
  assert(!jr::parse("", 0) && !jr::parse(nullptr, 3));
}

static void test_summary() {
  std::string b = fixture("summary");
  Overview o{};
  assert(parse_summary(b.data(), b.size(), o));
  assert(o.level == LEVEL_WARN && o.up == 514 && o.in_service == 653 && o.down == 75);
  assert(o.nproblems == 3 && o.problems[0].severity == SEV_CRITICAL && o.problems[1].severity == SEV_WARNING);
  assert(!strcmp(o.problems[0].title, "1 répéteur important semble en panne"));
  assert(strstr(o.problems[0].action, "l’alimentation"));
  // alerts: announced once, acknowledged when seen
  assert(critical_unacked(o) == 1);
  assert(take_new_critical(o) == 0 && take_new_critical(o) == -1);
  ack_all(o);
  assert(critical_unacked(o) == 0);
  Overview again = o;
  assert(parse_summary(b.data(), b.size(), again) && critical_unacked(again) == 0 && take_new_critical(again) == -1);
  const char* err = "{\"error\":\"Unknown endpoint\"}";
  assert(!parse_summary(err, strlen(err), again));
}

static void test_score_traffic() {
  std::string b = fixture("score");
  Overview o{};
  assert(parse_score(b.data(), b.size(), "be-bru", o));
  assert(fabsf(o.score - 66.3f) < 0.01f && o.nspark == SPARK && fabsf(o.spark[SPARK - 1] - 66.3f) < 0.01f);
  assert(!isnan(o.score_24h) && o.score_24h > 50 && o.score_24h < 80);
  assert(o.narea == SPARK && fabsf(o.area_score - 72.4f) < 0.01f && !isnan(o.area_24h));
  assert(parse_score(b.data(), b.size(), "", o) && o.narea == 0 && isnan(o.area_score));
  std::string t = fixture("traffic");
  assert(parse_traffic(t.data(), t.size(), o));
  assert(o.npkts == 24 && o.pkts_h == 1123.0f);   // last complete hour, not the running one (777)
  std::string obs = fixture("observers");
  assert(parse_total(obs.data(), obs.size()) == 36);
}

static void test_nodes() {
  std::string b = fixture("nodes");
  Nearby nb{};
  assert(parse_nodes_page(b.data(), b.size(), 50.8466f, 4.3528f, nb) == -1);
  assert(nb.n == NEAR_MAX);
  for (int i = 1; i < nb.n; i++) assert(nb.r[i - 1].km <= nb.r[i].km);
  assert(nb.r[0].km < 2 && strlen(nb.r[0].pk) == 64 && nb.r[0].name[0]);
  for (int i = 0; i < nb.n; i++) {
    assert(nb.r[i].status != ST_RETIRED && nb.r[i].status != ST_UNKNOWN);
    for (const char* p = nb.r[i].name; *p; p++) assert((unsigned char)*p < 0xE0);   // no emoji left
  }
  assert(!strcmp(home_area(nb), "be-bru") && !strcmp(area_name(home_area(nb)), "Bruxelles"));
  // a second pass of the same page does not duplicate entries beyond the cap
  assert(parse_nodes_page(b.data(), b.size(), 50.8466f, 4.3528f, nb) == -1 && nb.n == NEAR_MAX);
  const char* page = "{\"data\":{\"items\":[],\"next_offset\":200}}";
  assert(parse_nodes_page(page, strlen(page), 50, 4, nb) == 200);
  assert(parse_nodes_page("oops", 4, 50, 4, nb) == -2);
}

static void test_heard() {
  std::string b = fixture("heard");
  Heard h{};
  h.fetched = 7;
  assert(parse_heard(b.data(), b.size(), h));
  assert(h.fetched == 7 && h.receptions == 145 && h.adverts == 42 && h.last > 0);
  assert(h.observers > HEARD_OBS && h.nobs == HEARD_OBS && !strcmp(h.obs[0].name, "BE-BRU-Bécodok") && h.obs[0].count >= h.obs[1].count);
  assert(h.obs[0].min_hops == 0 && h.obs[0].best_snr > 0);
  assert(h.nrelays > 0 && !strcmp(h.relays[0].prefix, "51da") && h.relays[0].count == 28);
  const char* none = "{\"node\":\"ab\",\"days\":7,\"data\":{\"items\":[]}}";
  assert(parse_heard(none, strlen(none), h) && h.receptions == 0 && h.last == 0 && h.nobs == 0);
}

static void test_reach() {
  std::string b = fixture("reach");
  Reach r{};
  assert(parse_reach(b.data(), b.size(), r));
  assert(fabsf(r.street - 0.325f) < 1e-4f && fabsf(r.roof - 0.999f) < 1e-4f && !strcmp(r.advice, "window"));
  assert(r.nbest == 3 && !strcmp(r.best[0].name, "BE-BRU-Dansaert") && !strcmp(dir_fr(r.best[0].dir), "NO"));
  const char* far = "{\"error\":\"point more than 60 km from the region centre\"}";
  assert(!parse_reach(far, strlen(far), r));
}

static void test_format() {
  char s[48];
  fmt_ago(s, sizeof s, 30); assert(!strcmp(s, "à l’instant"));
  fmt_ago(s, sizeof s, 240); assert(!strcmp(s, "il y a 4 min"));
  fmt_ago(s, sizeof s, 3 * 3600 + 5); assert(!strcmp(s, "il y a 3 h"));
  fmt_ago(s, sizeof s, 2 * 86400); assert(!strcmp(s, "il y a 2 j"));
  fmt_km(s, sizeof s, 0.853f); assert(!strcmp(s, "850 m"));
  fmt_km(s, sizeof s, 2.44f); assert(!strcmp(s, "2,4 km"));
  fmt_km(s, sizeof s, 12.6f); assert(!strcmp(s, "13 km"));
  fmt_km(s, sizeof s, NAN); assert(!strcmp(s, "–"));
  fmt_dec(s, sizeof s, 8.25f, 1); assert(!strcmp(s, "8,2") || !strcmp(s, "8,3"));
  assert(!strcmp(bearing_fr(50.85f, 4.35f, 50.90f, 4.35f), "N"));
  assert(!strcmp(bearing_fr(50.85f, 4.35f, 50.80f, 4.30f), "SO"));
  float km = distance_km(50.8466f, 4.3528f, 50.8949f, 4.3415f);   // Grand-Place -> Atomium
  assert(km > 5.2f && km < 5.6f);
  char name[48] = "  \xf0\x9f\x87\xa7\xf0\x9f\x87\xaa" "TMGEEL01  Liège \xe2\x98\x80\xef\xb8\x8f ";
  clean_name(name);
  assert(!strcmp(name, "TMGEEL01 Liège"));
  assert(!strcmp(area_name("be-xyz"), "be-xyz"));
  fmt_int(s, sizeof s, 10771); assert(!strcmp(s, "10 771"));
  fmt_int(s, sizeof s, 845); assert(!strcmp(s, "845"));
  fmt_int(s, sizeof s, -1234567); assert(!strcmp(s, "-1 234 567"));
}

int main() {
  test_reader();
  test_hostile_numbers();
  test_summary();
  test_score_traffic();
  test_nodes();
  test_heard();
  test_reach();
  test_format();
  printf("network parse: all passed\n");
  return 0;
}
