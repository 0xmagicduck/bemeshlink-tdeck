// Réseau: repeater card, watched repeaters, province, #BEmesh, prefixes and the small decisions around them.
// SOURCES: src/apps/network/jsonr.cpp src/apps/network/netdata.cpp
#include "apps/network/netdata.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>

using namespace netdata;

static std::string fixture(const char* name) {
  std::string root = __FILE__;
  root = root.substr(0, root.rfind("/tests/"));
  FILE* f = fopen((root + "/sim/fixtures/bemeshlink.app/api/v1/" + name).c_str(), "rb");
  assert(f && "fixture missing");
  std::string s;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
  fclose(f);
  return s;
}

int main() {
  static Directory dir;
  static Nearby near;
  std::string s = fixture("nodes");
  assert(parse_nodes_page(s.data(), s.size(), 50.85f, 4.35f, near, &dir) == -1);
  assert(dir.n >= 20);

  static Card c;
  s = fixture("nodes_item");
  assert(parse_node(s.data(), s.size(), c));
  assert(c.status == ST_UP && c.nneigh == 4 && !strcmp(c.clock, "drift"));
  assert(dir_find(dir, c.neigh[0].id) && !dir_find(dir, 0));
  assert(!strcmp(dir_find(dir, key_id(c.pk))->name, "BE-BRU-Dansaert"));
  s = fixture("history_item");
  assert(parse_history(s.data(), s.size(), c) && strlen(c.hours) == HOURS);
  assert(!parse_node("{\"error\":\"Unknown identifier\"}", 30, c));
  assert(key_id("0eac7b61ff") == 0x0eac7b61 && key_id("0eac") == 0 && key_id("zzzzzzzz") == 0);

  // a watched repeater rings once down, once back, never for a flicker through "uncertain"
  Watched w = {};
  assert(watch_update(w, ST_UP) == 0);
  assert(watch_update(w, ST_UNCERTAIN) == 0);
  assert(watch_update(w, ST_LIKELY_DOWN) == -1);
  assert(watch_update(w, ST_DOWN) == 0);
  assert(watch_update(w, ST_UNCERTAIN) == 0);
  assert(watch_update(w, ST_DOWN) == 0);
  assert(watch_update(w, ST_UP) == 1);

  static Province p;
  snprintf(p.area, sizeof p.area, "be-bru");
  s = fixture("incidents");
  assert(parse_incidents(s.data(), s.size(), p) && p.ninc == 2 && p.total == 2 && p.inc[0].n_cut == 3);
  s = fixture("bottlenecks");
  assert(parse_bottlenecks(s.data(), s.size(), dir, p) && p.nbusy == 1 && p.nsingle == 2 && p.load > 0.1f);
  snprintf(p.area, sizeof p.area, "be-wlg");
  assert(parse_bottlenecks(s.data(), s.size(), dir, p) && p.nbusy == 0 && p.nsingle == 0 && isnan(p.load));

  Bemesh b;
  s = fixture("bemesh");
  c = {};
  std::string n = fixture("nodes_item");
  assert(parse_node(n.data(), n.size(), c));
  assert(parse_bemesh(s.data(), s.size(), c.pk, b) && b.found && b.state[1] == CHECK_WARN && b.value[1] == 12);
  assert(b.state[4] == CHECK_UNKNOWN && b.state[0] == CHECK_OK);
  assert(parse_bemesh(s.data(), s.size(), "00", b) && !b.found);

  Prefixes pre;
  s = fixture("prefixes/suggest");
  assert(parse_prefixes(s.data(), s.size(), pre) && pre.n1 == 4 && pre.n2 == 2 && !strcmp(pre.one[0].prefix, "79"));

  Overview o = {};
  s = fixture("summary");
  assert(parse_summary(s.data(), s.size(), o) && o.followed == 390 && o.followed_up == 343);
  assert(score_due(o, "", 1000, 1800));
  o.score_fetched = 1000;
  o.nspark = 1;
  assert(!score_due(o, "", 2000, 1800) && score_due(o, "", 2800, 1800) && score_due(o, "be-bru", 2000, 1800));

  char t[16] = "aé€z";
  cut_utf8(t, 5);
  assert(!strcmp(t, "aé"));
  cut_utf8(t, 16);
  assert(!strcmp(t, "aé"));
  char d[16];
  fmt_dec(d, sizeof d, -2.5f, 1);
  assert(!strcmp(d, "−2,5"));
  puts("network pages ok");
}
