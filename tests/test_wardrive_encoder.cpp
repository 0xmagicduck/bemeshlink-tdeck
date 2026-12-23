// Wardrive: packet parsing and the MeshMapper item encoder (format accepted by meshinsight/wardrive.py).
// SOURCES: src/apps/wardrive/wd_core.cpp
#include "apps/wardrive/wd_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

using namespace wd;

static Origin origin() { Origin o{"A0A1A2A3", 22, 869.618f}; return o; }
static Where where() { Where w{1797600000u, 50.846601, 4.352802, true, 61.4f}; return w; }

static void test_parse() {
  // flood GRP_TXT, path 2 one-byte hops (4e, 77), payload 3 bytes
  const uint8_t f[] = {(PT_GRP_TXT << 2) | ROUTE_FLOOD, 2, 0x4e, 0x77, 0xaa, 0xbb, 0xcc};
  Pkt p;
  assert(parse_packet(f, sizeof f, p));
  assert(p.route == ROUTE_FLOOD && p.type == PT_GRP_TXT && p.hops == 2 && p.hash_size == 1);
  assert(p.payload_len == 3 && p.payload[0] == 0xaa);
  char id[9];
  hop_hex(p, 0, id); assert(!strcmp(id, "4e"));
  assert(direct_hop(p, id) && !strcmp(id, "77"));
  // transport flood, 2-byte hashes, one hop
  const uint8_t t[] = {(PT_GRP_TXT << 2) | ROUTE_TFLOOD, 1, 2, 3, 4, (1 << 6) | 1, 0x4e, 0x1a, 0x99};
  assert(parse_packet(t, sizeof t, p) && p.hops == 1 && p.hash_size == 2 && p.payload_len == 1);
  hop_hex(p, 0, id); assert(!strcmp(id, "4e1a"));
  // truncated path
  const uint8_t bad[] = {(PT_GRP_TXT << 2) | ROUTE_FLOOD, 3, 0x4e};
  assert(!parse_packet(bad, sizeof bad, p));
  // 4-byte hash size is reserved
  const uint8_t r[] = {(PT_GRP_TXT << 2) | ROUTE_FLOOD, (3 << 6) | 1, 1, 2, 3, 4};
  assert(!parse_packet(r, sizeof r, p));
}

static void test_disc() {
  uint8_t req[DISC_REQ_LEN];
  disc_request(0x11223344, req);
  assert(req[0] == 0x80 && req[1] == 0x04 && req[2] == 0x44 && req[5] == 0x11 && req[6] == 0 && req[9] == 0);
  uint8_t ans[38] = {0x92, (uint8_t)(int8_t)-26, 0x44, 0x33, 0x22, 0x11};
  for (int i = 0; i < 32; i++) ans[6 + i] = (uint8_t)(0x4e + i);
  DiscAnswer a;
  assert(parse_disc_answer(ans, sizeof ans, a));
  assert(a.tag == 0x11223344 && a.remote_snr == -6.5f && a.pub_key[0] == 0x4e);
  assert(!parse_disc_answer(ans, 14, a));      // prefix-only answer: we asked for full keys
  ans[0] = 0x91;                                // a chat node, not a repeater
  assert(!parse_disc_answer(ans, sizeof ans, a));
}

static void test_heard() {
  Heard h[MAX_HEARD]; int n = 0;
  heard_add_echo(h, n, "4e", false, 0);
  heard_add_echo(h, n, "4e", true, 7.25f);
  heard_add_echo(h, n, "4e", true, 3.0f);       // worse: kept 7.25
  heard_add_echo(h, n, "77", false, 0);
  char s[128];
  assert(heard_text(h, n, s, sizeof s) > 0);
  assert(!strcmp(s, "4E(7.25),77(null)"));
  n = 0;
  assert(heard_text(h, n, s, sizeof s) == 4 && !strcmp(s, "None"));
}

static void test_items() {
  Heard h[MAX_HEARD]; int n = 0;
  heard_add_echo(h, n, "4e", true, 12.25f);
  char out[512];
  int len = encode_tx(where(), origin(), h, n, out, sizeof out);
  assert(len > 0 && (int)strlen(out) == len);
  const char* want =
    "{\"type\":\"TX\",\"lat\":50.846601,\"lon\":4.352802,\"timestamp\":1797600000,\"altitude\":61,\"altitude_ref\":\"msl\","
    "\"contact\":\"A0A1A2A3\",\"power\":\"0.158w\",\"radio_freq\":\"869.618\",\"client\":\"bemeshlink-tdeck\","
    "\"heard_repeats\":\"4E(12.25)\"}";
  if (strcmp(out, want)) { printf("%s\n", out); assert(0); }

  len = encode_rx(where(), origin(), "77", -3.5f, out, sizeof out);
  assert(len > 0 && strstr(out, "\"type\":\"RX\"") && strstr(out, "\"heard_repeats\":\"77(-3.50)\""));

  len = encode_disc(where(), origin(), nullptr, out, sizeof out);
  assert(len > 0 && strstr(out, "\"type\":\"DISC\"") && strstr(out, "\"repeater_id\":null}"));

  DiscAnswer a{1, 4.5f, {}};
  for (int i = 0; i < 32; i++) a.pub_key[i] = (uint8_t)(0x4e + i);
  n = 0;
  assert(heard_add_disc(h, n, a, 6.75f, -97));
  assert(!heard_add_disc(h, n, a, 1, -100));    // same key twice
  len = encode_disc(where(), origin(), &h[0], out, sizeof out);
  assert(len > 0);
  assert(strstr(out, "\"repeater_id\":\"4E\",\"public_key\":\"4e4f505152"));
  assert(strstr(out, "\"local_snr\":6.75,\"remote_snr\":4.50,\"local_rssi\":-97}"));
  // discovery answers are not echoes
  char s[64];
  heard_text(h, n, s, sizeof s);
  assert(!strcmp(s, "None"));

  // no altitude, and a buffer too small
  Where w = where(); w.has_alt = false;
  len = encode_tx(w, origin(), h, 0, out, sizeof out);
  assert(len > 0 && !strstr(out, "altitude") && strstr(out, "\"heard_repeats\":\"None\""));
  assert(encode_tx(w, origin(), h, 0, out, 40) == -1);
}

static void test_batch() {
  const char lines[] = "{\"a\":1}\n{\"b\":2}\n\n{\"c\":3";   // last line torn by a power cut
  char out[128]; int items = 0;
  int len = batch_body(lines, sizeof lines - 1, out, sizeof out, &items);
  assert(len > 0 && items == 2);
  assert(!strcmp(out, "{\"data\":[{\"a\":1},{\"b\":2}]}"));
  assert(batch_body("", 0, out, sizeof out, &items) > 0 && items == 0);
  assert(batch_body(lines, sizeof lines - 1, out, 12, &items) == -1);

  assert(parse_upload_reply("{\"success\": true, \"accepted\": 3, \"duplicates\": 1, \"rejected\": 0}") == 4);
  assert(parse_upload_reply("{\"success\":true,\"accepted\":0,\"duplicates\":0,\"rejected\":2}") == 0);
  assert(parse_upload_reply("{\"success\": false, \"error\": \"x\"}") == -1);
  assert(parse_upload_reply("not json") == -1);
}

static void test_same_id() {   // 2-byte paths: the echo says "4e1a", the discovery answer "4e"
  Heard l[MAX_HEARD];
  int n = 0;
  heard_add_echo(l, n, "4e1a", true, 5);
  DiscAnswer a{};
  a.pub_key[0] = 0x4e; a.pub_key[1] = 0x1a;
  assert(heard_add_disc(l, n, a, 4, -90));
  assert(n == 2 && same_heard(l[0], l[1]) && same_heard(l[1], l[0]));
  a.pub_key[1] = 0xff;   // another repeater sharing the first byte: the full key tells them apart
  assert(heard_add_disc(l, n, a, 4, -90) && !same_heard(l[0], l[2]) && !same_heard(l[1], l[2]));
  heard_add_echo(l, n, "4eff", true, 1);
  assert(!same_heard(l[0], l[3]) && same_heard(l[2], l[3]));
  assert(same_id("4e", "4e1a") && !same_id("4e1b", "4e1a") && !same_id("", "4e"));
}

int main() {
  test_same_id();
  test_parse();
  test_disc();
  test_heard();
  test_items();
  test_batch();
  return 0;
}
