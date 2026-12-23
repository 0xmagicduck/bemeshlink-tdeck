// SOURCES: src/ui/home_layout.cpp
#include "ui/home_layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

using namespace ui;
static const char* const ids[] = {"messages", "nodes", "map", "settings"};

static void check(const char* saved, const char* expected) {
  HomeApp a[HOME_MAX];
  int n = home_parse(saved, ids, 4, "settings", a);
  assert(n == 4);
  char out[128];
  home_format(a, n, ids, out, sizeof out);
  if (strcmp(out, expected)) { printf("%s -> %s, want %s\n", saved, out, expected); assert(false); }
}

int main() {
  check("", "messages,nodes,map,settings");
  check("map,-nodes,messages,settings", "map,-nodes,messages,settings");
  check("map,gone,map,,-", "map,messages,nodes,settings");   // unknown, repeated, empty
  check("-settings", "settings,messages,nodes,map");          // never hidden
  check("nod,mapx", "messages,nodes,map,settings");           // prefixes are not ids
  char small[8];
  HomeApp a[HOME_MAX];
  int n = home_parse("", ids, 4, nullptr, a);
  home_format(a, n, ids, small, sizeof small);   // truncates, never overflows
  assert(strlen(small) < sizeof small);
  puts("home layout ok");
  return 0;
}
