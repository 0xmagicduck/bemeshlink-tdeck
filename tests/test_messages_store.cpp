// Host tests for the messages store: index persistence, history log, folding, compaction, budget.
// SOURCES: src/apps/messages/msg_store.cpp src/apps/messages/msg_codec.cpp
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <string>
#include "apps/messages/msg_store.h"

// In-memory stand-in for SPIFFS.
static std::map<std::string, std::string> g_fs;
namespace sys {
bool file_read(const char* p, void* buf, uint32_t max, uint32_t& len) {
  auto it = g_fs.find(p); if (it == g_fs.end()) return false;
  len = (uint32_t)std::min<size_t>(max, it->second.size()); memcpy(buf, it->second.data(), len); return true;
}
bool file_write(const char* p, const void* buf, uint32_t len) { g_fs[p].assign((const char*)buf, len); return true; }
bool file_append(const char* p, const void* buf, uint32_t len) { g_fs[p].append((const char*)buf, len); return true; }
bool file_remove(const char* p) { return g_fs.erase(p) > 0; }
uint32_t file_size(const char* p) { auto it = g_fs.find(p); return it == g_fs.end() ? 0 : (uint32_t)it->second.size(); }
uint32_t millis() { return 0; }
}

using namespace msgstore;

int main() {
  assert(begin() && count() == 0);
  Conv* ch = add_channel("#belgium");
  uint8_t key[32]; for (int i = 0; i < 32; i++) key[i] = (uint8_t)i;
  Conv* dm = add_dm(key, "Marie");
  assert(count() == 2 && find_channel("#belgium") == ch && find_dm(key) == dm);

  // messages, a reaction from someone, our own reaction, a delivery update
  uint32_t a = add_message(ch, 0, 1704067200, 2, 28, "Marie", "Hello");
  uint32_t b = add_message(ch, F_OUT | (ST_NONE << 1), 1704067300, 0xFF, 0, "Arborisis", "Salut à tous");
  assert(a == 1 && b == 2 && ch->last == 1704067300 && !strcmp(ch->preview, "Vous : Salut à tous"));
  add_reaction(ch, false, "Tom", "@[Marie]👍\nb45pc4ek");
  add_reaction(ch, false, "Sophie", "@[Marie]👍\nb45pc4ek");
  add_reaction(ch, true, "Arborisis", "@[Marie]❤️\nb45pc4ek");
  add_reaction(ch, false, "Tom", "@[Nobody]👍\nb45pc4ek");   // matches nothing: dropped
  uint32_t d = add_message(dm, F_OUT | (ST_SENDING << 1), 1704067400, 0xFF, 0, "Arborisis", "Tu viens ?");
  set_state(dm, d, ST_DELIVERED);
  add_message(dm, 0, 1704067500, 1, 0, "", "@[Arborisis]\n>Tu viens ?\nOui, j'arrive");
  assert(!strcmp(dm->preview, "Oui, j'arrive"));

  static Msg m[KEEP];
  int n = load(ch, m, KEEP);
  assert(n == 2 && m[0].nreact == 2);
  assert(!strcmp(m[0].react[0].emoji, "👍") && m[0].react[0].count == 2 && !m[0].react[0].mine);
  assert(!strcmp(m[0].react[1].emoji, "❤️") && m[0].react[1].mine);
  assert(m[0].hops == 2 && m[0].snr4 == 28 && !strcmp(m[0].sender, "Marie"));
  n = load(dm, m, KEEP);
  assert(n == 2 && state_of(m[0].flags) == ST_DELIVERED && (m[0].flags & F_OUT));

  // index survives a "reboot"
  flush(true);
  int saved = count();
  // simulate reboot by re-reading the file into a fresh state: begin() is idempotent, so check the bytes
  assert(g_fs.count("/msg_idx") && g_fs["/msg_idx"].size() == 8 + saved * sizeof(Conv));
  Conv* keep = ch;
  remove(dm);
  assert(keep == find_channel("#belgium") && !find_dm(key));   // other pointers unaffected

  // compaction: 300 messages keep the newest KEEP, the file stays bounded
  Conv* big = add_channel("#brussels");
  for (int i = 0; i < 300; i++) {
    char t[32]; snprintf(t, sizeof t, "message %d", i);
    add_message(big, 0, 1800000000 + i, 1, 0, "Tom", t);
  }
  assert(big->records < KEEP + SLACK);
  n = load(big, m, KEEP);
  assert(n == KEEP && !strcmp(m[KEEP - 1].text, "message 299") && !strcmp(m[0].text, "message 200"));
  assert(big->records == KEEP);
  // folded reactions survive a compaction
  add_reaction(big, false, "Marie", "r:0000:00");   // MeshCore Open form, no match: ignored
  char wire[64]; msg::build_reaction(wire, sizeof wire, true, "🔥", "Tom", "message 299", 1800000299);
  add_reaction(big, false, "Marie", wire);
  for (int i = 0; i < SLACK + 5; i++) add_message(big, 0, 1800001000 + i, 1, 0, "Tom", "x");
  n = load(big, m, KEEP);
  bool found = false;
  for (int i = 0; i < n; i++) if (!strcmp(m[i].text, "message 299")) found = m[i].nreact == 1 && m[i].react[0].count == 1;
  assert(found);

  // global budget: many large conversations never exceed BUDGET
  char longtxt[161]; memset(longtxt, 'z', 160); longtxt[160] = 0;
  for (int c = 0; c < 40; c++) {
    char nm[16]; snprintf(nm, sizeof nm, "#c%d", c);
    Conv* x = add_channel(nm);
    for (int i = 0; i < 110; i++) add_message(x, 0, 1900000000 + c * 1000 + i, 1, 0, "Tom", longtxt);
  }
  assert(total_bytes() <= BUDGET);
  uint32_t on_disk = 0;
  for (auto& f : g_fs) if (f.first != "/msg_idx") on_disk += (uint32_t)f.second.size();
  assert(on_disk == total_bytes());

  // sorting by last activity, removal
  int order[MAX_CONVS];
  int k = sorted(order, MAX_CONVS);
  for (int i = 1; i < k; i++) assert(at(order[i - 1])->last >= at(order[i])->last);
  Conv* pin = find_channel("#c5");   // pinned: first whatever its age
  pin->flags |= CF_PINNED;
  k = sorted(order, MAX_CONVS);
  assert(at(order[0]) == pin);
  for (int i = 2; i < k; i++) assert(at(order[i - 1])->last >= at(order[i])->last);
  pin->flags = 0;
  Conv* gone = find_channel("#c0");
  remove(gone);
  assert(!find_channel("#c0"));

  // slots: when full, the oldest DM is evicted, channels stay
  for (int i = 0; i < MAX_CONVS + 5; i++) {
    uint8_t k2[32] = {0}; k2[0] = 0xEE; k2[1] = (uint8_t)i;
    Conv* x = add_dm(k2, "x");
    assert(!x || find_dm(k2) == x);   // an evicted last slot must stay inside the index
    if (x) x->last = 2000000000 + i;
  }
  int live = 0;
  for (int i = 0; i < count(); i++) if (at(i)) live++;
  assert(live == MAX_CONVS && find_channel("#belgium"));

  // a corrupt record (name_len past the 31-byte name) stops the load instead of overflowing
  {
    Conv* bad = add_channel("#corrupt");
    add_message(bad, 0, 2100000000, 1, 0, "Tom", "avant");
    int before = load(bad, m, KEEP);
    assert(before == 1);
    char p[24]; path_of(bad, p, sizeof p);
    uint8_t rec[16 + 255] = {1, 0, 0xFF, 0};
    rec[12] = 200; rec[13] = 10;   // name_len, text_len
    g_fs[p].append((const char*)rec, sizeof rec);
    n = load(bad, m, KEEP);
    assert(n == before);
  }

  // preview of a reply reads as its body; newlines flattened
  char pv[64];
  make_preview(pv, sizeof pv, true, false, "Marie", "ligne 1\nligne 2");
  assert(!strcmp(pv, "Marie : ligne 1 ligne 2"));
  make_preview(pv, sizeof pv, false, false, nullptr, "@[Tom] et @[Marie] ok");
  assert(!strcmp(pv, "@Tom et @Marie ok"));
  {   // the list is ordered by our clock, a room post's preview names its author
    uint8_t k[32] = {9};
    Conv* room = add_dm(k, "Salon");
    add_message(room, 0, 12, 1, 0, "Marie", "salut", 1797600000);
    assert(room->last == 1797600000);
    assert(!strcmp(room->preview, "Marie : salut"));
    add_message(room, 0, 13, 1, 0, "Salon", "bienvenue");
    assert(room->last == 13 && !strcmp(room->preview, "bienvenue"));
  }
  puts("messages store ok");
  return 0;
}
